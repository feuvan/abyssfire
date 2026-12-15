// Pure UE-free 8-way hysteresis locomotion and deterministic secondary bone-spring math rules.
// Kept UE-free and Windows-macro-safe so PresentationTests and present_macro_shim verify all invariants
// outside the engine, while FAbyssAnimProxy applies the resulting POD angles on the animation worker thread.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace AbyssLocomotionBlendRules
{
	inline constexpr float BackpedalEnterDeg = 118.f;
	inline constexpr float BackpedalExitDeg = 102.f;
	inline constexpr float MaxBodyLagDeg = 55.f;
	inline constexpr float MaxBankRollDeg = 10.f;
	inline constexpr float MaxAccelPitchDeg = 8.f;
	inline constexpr float MaxSpringSubStepSec = 1.f / 120.f;

	inline float UnwindDegrees(float Deg)
	{
		float R = std::fmod(Deg + 180.f, 360.f);
		if (R < 0.f)
		{
			R += 360.f;
		}
		return R - 180.f;
	}

	inline float DeltaAngleDegrees(float FromDeg, float ToDeg)
	{
		return UnwindDegrees(ToDeg - FromDeg);
	}

	struct FStrafeLocomotionResult
	{
		float BodyYawDeg = 0.f;
		float TorsoTwistDeg = 0.f;
		bool bBackpedalLegs = false;
		// 8-way travel sector relative to aim: 0=Fwd, 1=FwdR, 2=Right, 3=BackR, 4=Back, 5=BackL, 6=Left, 7=FwdL
		int32_t Sector8 = 0;
	};

	/**
	 * Evaluates split lower-body yaw, spine twist, 8-way relative travel sector, and backpedal state with a 16-degree
	 * hysteresis band (enter > 118 deg, exit < 102 deg) so strafing near 110 deg never snaps or chatters legs.
	 */
	inline FStrafeLocomotionResult EvaluateStrafeYawAndBackpedal(float MoveYawDeg, float AimYawDeg, bool bWasBackpedaling)
	{
		FStrafeLocomotionResult Out;
		const float DeltaDeg = DeltaAngleDegrees(MoveYawDeg, AimYawDeg);
		const float AbsDelta = std::fabs(DeltaDeg);

		Out.bBackpedalLegs = bWasBackpedaling ? (AbsDelta >= BackpedalExitDeg) : (AbsDelta > BackpedalEnterDeg);

		if (Out.bBackpedalLegs)
		{
			const float ReverseMoveYaw = UnwindDegrees(MoveYawDeg + 180.f);
			const float RevDelta = DeltaAngleDegrees(ReverseMoveYaw, AimYawDeg);
			const float Sign = RevDelta >= 0.f ? 1.f : -1.f;
			Out.BodyYawDeg = std::fabs(RevDelta) <= MaxBodyLagDeg
				? ReverseMoveYaw
				: UnwindDegrees(AimYawDeg - Sign * MaxBodyLagDeg);
		}
		else
		{
			const float Sign = DeltaDeg >= 0.f ? 1.f : -1.f;
			Out.BodyYawDeg = AbsDelta <= MaxBodyLagDeg
				? MoveYawDeg
				: UnwindDegrees(AimYawDeg - Sign * MaxBodyLagDeg);
		}

		Out.TorsoTwistDeg = std::clamp(DeltaAngleDegrees(Out.BodyYawDeg, AimYawDeg), -MaxBodyLagDeg, MaxBodyLagDeg);

		float RelDeg = std::fmod(MoveYawDeg - AimYawDeg, 360.f);
		if (RelDeg < 0.f)
		{
			RelDeg += 360.f;
		}
		Out.Sector8 = static_cast<int32_t>(std::floor((RelDeg + 22.5f) / 45.f)) % 8;
		return Out;
	}

	/** Banking roll (degrees, clamped to [-10, +10]) proportional to turn angular velocity and normalized move speed. */
	inline float ComputeTurnBankRollDeg(float TurnRateDegPerSec, float SpeedRatio01)
	{
		const float Ratio = std::clamp(SpeedRatio01, 0.f, 1.f);
		return std::clamp(TurnRateDegPerSec * 0.028f * Ratio, -MaxBankRollDeg, MaxBankRollDeg);
	}

	/** Forward/back lean pitch (degrees, clamped to [-8, +8]) proportional to longitudinal acceleration (cm/s^2). */
	inline float ComputeAccelPitchDeg(float AccelCmS2)
	{
		return std::clamp(AccelCmS2 * 0.0045f, -MaxAccelPitchDeg, MaxAccelPitchDeg);
	}

	/** Deterministic damped second-order spring state for worker-safe procedural secondary bone motion (Zero Chaos). */
	struct FBoneSpringState
	{
		float Value = 0.f;
		float Velocity = 0.f;

		void Reset(float InitialValue = 0.f)
		{
			Value = InitialValue;
			Velocity = 0.f;
		}
	};

	inline void ImpulseBoneSpring(FBoneSpringState& State, float DeltaVelocity, float MaxAbsVelocity = 900.f)
	{
		if (!std::isfinite(DeltaVelocity))
		{
			return;
		}
		State.Velocity = std::clamp(State.Velocity + DeltaVelocity, -MaxAbsVelocity, MaxAbsVelocity);
	}

	/**
	 * Advances a 1D spring-damper with fixed-bound symplectic sub-stepping (h <= 1/120 s).
	 * Unconditionally stable and deterministic across variable frame deltas [1ms, 200ms] with zero NaN / divergence.
	 */
	inline float StepBoneSpring(FBoneSpringState& State, float Target, float Stiffness, float DampingRatio,
		float DeltaSec, float MaxAbsValue = 35.f)
	{
		if (!std::isfinite(DeltaSec) || DeltaSec <= 0.f)
		{
			return State.Value;
		}
		const float SafeTarget = std::isfinite(Target) ? std::clamp(Target, -MaxAbsValue, MaxAbsValue) : 0.f;
		const float SafeStiff = std::clamp(Stiffness, 1.f, 900.f);
		const float SafeZeta = std::clamp(DampingRatio, 0.15f, 2.5f);
		const float ClampedDt = (std::min)(DeltaSec, 0.2f);
		const float Damping = 2.f * SafeZeta * std::sqrt(SafeStiff);

		const int SubSteps = std::clamp(static_cast<int>(std::ceil(ClampedDt / MaxSpringSubStepSec)), 1, 24);
		const float H = ClampedDt / static_cast<float>(SubSteps);
		for (int i = 0; i < SubSteps; ++i)
		{
			const float Accel = SafeStiff * (SafeTarget - State.Value) - Damping * State.Velocity;
			State.Velocity += Accel * H;
			State.Value += State.Velocity * H;
		}

		if (!std::isfinite(State.Value) || !std::isfinite(State.Velocity))
		{
			State.Reset(0.f);
			return 0.f;
		}
		if (State.Value > MaxAbsValue)
		{
			State.Value = MaxAbsValue;
			if (State.Velocity > 0.f)
			{
				State.Velocity = 0.f;
			}
		}
		else if (State.Value < -MaxAbsValue)
		{
			State.Value = -MaxAbsValue;
			if (State.Velocity < 0.f)
			{
				State.Velocity = 0.f;
			}
		}
		return State.Value;
	}
}
