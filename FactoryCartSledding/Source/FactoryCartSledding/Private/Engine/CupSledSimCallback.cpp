#include "Engine/CupSledSimCallback.h"

#include "Chaos/Particle/ParticleUtilities.h"
#include "Core/SledPhysics.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"

FName FCupSledSimCallback::GetFNameForStatId() const
{
	const static FLazyName StaticName("FCupSledSimCallback");
	return StaticName;
}

void FCupSledSimCallback::OnPreSimulate_Internal()
{
	const FCupSledSimInput* Input = GetConsumerInput_Internal();
	if (Input == nullptr)
	{
		return;
	}

	for (const uint32 RemovedId : Input->RemovedSledIds)
	{
		SimStates.Remove(RemovedId);
	}

	if (Input->Packets.Num() == 0)
	{
		return;
	}

	const double Dt = static_cast<double>(GetDeltaTime_Internal());
	if (Dt <= 0.0)
	{
		return;
	}

	FCupSledSimOutput& Output = GetProducerOutputData_Internal();
	Output.Results.Reserve(Input->Packets.Num());

	for (const FCupSledVehicleSimPacket& Packet : Input->Packets)
	{
		if (Packet.Proxy == nullptr || Packet.Proxy->GetMarkedDeleted())
		{
			continue;
		}

		Chaos::FRigidBodyHandle_Internal* Handle = Packet.Proxy->GetPhysicsThreadAPI();
		if (Handle == nullptr)
		{
			continue;
		}

		const Chaos::EObjectStateType ObjState = Handle->ObjectState();
		if (ObjState != Chaos::EObjectStateType::Dynamic && ObjState != Chaos::EObjectStateType::Sleeping)
		{
			continue;
		}

		CupSled::Core::FSledSimState& State = SimStates.FindOrAdd(Packet.SledId);
		if (Packet.bForceResetState)
		{
			State = CupSled::Core::FSledSimState{};
			Handle->SetV(Chaos::FVec3(0.0), false);
			Handle->SetW(Chaos::FVec3(0.0), false);
		}

		if (Packet.bHasDriver && ObjState == Chaos::EObjectStateType::Sleeping)
		{
			Handle->SetObjectState(Chaos::EObjectStateType::Dynamic, false, false);
		}

		if (auto* LowLevel = Packet.Proxy->GetHandle_LowLevel())
		{
			if (auto* RigidHandle = LowLevel->CastToRigidParticle())
			{
				const Chaos::FRealSingle CurDepenVel = RigidHandle->InitialOverlapDepenetrationVelocity();
				if (CurDepenVel <= 0.0f || CurDepenVel > 150.0f)
				{
					RigidHandle->SetInitialOverlapDepenetrationVelocity(150.0f);
				}
			}
		}

		const Chaos::FVec3 Pos = Handle->X();
		const Chaos::FRotation3 Rot = Handle->R();
		const Chaos::FVec3 Vel = Handle->V();
		const Chaos::FVec3 AngVel = Handle->W();

		CupSled::Core::FSledBodyState Body;
		Body.Position = {Pos.X, Pos.Y, Pos.Z};
		Body.Rotation = {Rot.X, Rot.Y, Rot.Z, Rot.W};
		Body.LinearVelocityCmPerSec = {Vel.X, Vel.Y, Vel.Z};
		Body.AngularVelocityRadPerSec = {AngVel.X, AngVel.Y, AngVel.Z};
		Body.GravityZCmPerSec2 = Packet.GravityZCmPerSec2;
		Body.bHasDriver = Packet.bHasDriver;
		Body.bSubmergedInWater = Packet.bSubmergedInWater;

		if (!Packet.bForceResetState &&
		    CupSled::Core::ClampExternalContactVelocitySpike(Body.LinearVelocityCmPerSec, State, Packet.bHasDriver,
		                                                     Packet.bSubmergedInWater))
		{
			Handle->SetV(Chaos::FVec3(Body.LinearVelocityCmPerSec.X, Body.LinearVelocityCmPerSec.Y,
			                          Body.LinearVelocityCmPerSec.Z),
			             false);
		}

		const CupSled::Core::FSledForceOutput Forces =
		    CupSled::Core::StepSledPhysics(Body, Packet.Input, Packet.Probes, Packet.GrindSample, Packet.Config, Dt,
		                                   State, Packet.CartFlipSpecs, Packet.NumCartFlipSpecs, &Packet.VertProbe);

		if (Forces.bShouldWakeBody && Handle->ObjectState() == Chaos::EObjectStateType::Sleeping)
		{
			Handle->SetObjectState(Chaos::EObjectStateType::Dynamic, false, false);
		}

		const Chaos::FReal Mass = Handle->M();
		if (Mass > 0.0)
		{
			const Chaos::FVec3 ForceVec(Forces.LinearAccelCmPerSec2.X * Mass, Forces.LinearAccelCmPerSec2.Y * Mass,
			                            Forces.LinearAccelCmPerSec2.Z * Mass);
			if (!ForceVec.IsNearlyZero())
			{
				Handle->AddForce(ForceVec, false);
			}

			const Chaos::FVec3 AngAccelVec(Forces.AngularAccelRadPerSec2.X, Forces.AngularAccelRadPerSec2.Y,
			                               Forces.AngularAccelRadPerSec2.Z);
			if (!AngAccelVec.IsNearlyZero())
			{
				const Chaos::FMatrix33 WorldInertia = Chaos::FParticleUtilitiesXR::GetWorldInertia(Handle);
				Handle->AddTorque(WorldInertia * AngAccelVec, false);
			}

			const Chaos::FVec3 ImpVel(Forces.LinearVelocityImpulseCmPerSec.X, Forces.LinearVelocityImpulseCmPerSec.Y,
			                          Forces.LinearVelocityImpulseCmPerSec.Z);
			if (!ImpVel.IsNearlyZero())
			{
				Handle->SetLinearImpulse(Handle->LinearImpulse() + ImpVel * Mass, false, false);
			}
		}

		if (Forces.bApplyGrindVelocityTarget)
		{
			const Chaos::FVec3 TargetVel(Forces.GrindVelocityTargetCmPerSec.X, Forces.GrindVelocityTargetCmPerSec.Y,
			                             Forces.GrindVelocityTargetCmPerSec.Z);
			Handle->SetV(TargetVel, false);
		}
		else if (Forces.bApplyVertVelocityTarget)
		{
			const Chaos::FVec3 TargetVel(Forces.VertVelocityTargetCmPerSec.X, Forces.VertVelocityTargetCmPerSec.Y,
			                             Forces.VertVelocityTargetCmPerSec.Z);
			Handle->SetV(TargetVel, false);
		}
		if (Forces.bApplyVertAngularVelocityTarget)
		{
			const Chaos::FVec3 TargetW(Forces.VertAngularVelocityTargetRadPerSec.X,
			                           Forces.VertAngularVelocityTargetRadPerSec.Y,
			                           Forces.VertAngularVelocityTargetRadPerSec.Z);
			Handle->SetW(TargetW, false);
		}

		FCupSledVehicleSimResult Result;
		Result.SledId = Packet.SledId;
		Result.SimState = State;
		Result.VisualBankAngleDeg = Forces.VisualBankAngleDeg;
		Result.SimDt = static_cast<float>(Dt);
		Result.Events.Reserve(static_cast<int32>(Forces.Events.size()));
		for (const CupSled::Core::FSledTrickEvent& Ev : Forces.Events)
		{
			Result.Events.Add(Ev);
		}
		Output.Results.Add(MoveTemp(Result));
	}
}
