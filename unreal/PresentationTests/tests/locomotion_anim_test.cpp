// Presentation tests for 8-way hysteresis strafe/backpedal locomotion & deterministic procedural bone springs.
#include "doctest/doctest.h"

#include "Anim/AbyssLocomotionBlendRules.h"

#include <cmath>
#include <limits>

using namespace AbyssLocomotionBlendRules;

TEST_SUITE("locomotion_anim")
{
	TEST_CASE("8-way strafe sectors cover all cardinal and diagonal directions cleanly")
	{
		for (int32_t Sector = 0; Sector < 8; ++Sector)
		{
			const float MoveYaw = static_cast<float>(Sector) * 45.f;
			const FStrafeLocomotionResult Res = EvaluateStrafeYawAndBackpedal(MoveYaw, 0.f, false);
			CHECK(Res.Sector8 == Sector);
			CHECK(std::fabs(Res.TorsoTwistDeg) <= MaxBodyLagDeg + 1e-3f);
		}
	}

	TEST_CASE("backpedal hysteresis deadband eliminates 110-degree leg chatter")
	{
		// Sweeping forward -> backward: stays forward through 105..117 deg, enters backpedal above 118 deg.
		bool bBack = false;
		for (float Angle : { 80.f, 100.f, 110.f, 115.f, 117.5f })
		{
			const FStrafeLocomotionResult Res = EvaluateStrafeYawAndBackpedal(Angle, 0.f, bBack);
			CHECK_FALSE(Res.bBackpedalLegs);
			bBack = Res.bBackpedalLegs;
		}
		{
			const FStrafeLocomotionResult Res = EvaluateStrafeYawAndBackpedal(120.f, 0.f, bBack);
			CHECK(Res.bBackpedalLegs);
			bBack = Res.bBackpedalLegs;
		}
		// Sweeping backward -> forward across the 110 deg midpoint: stays backpedaling until below 102 deg.
		for (float Angle : { 116.f, 110.f, 106.f, 102.5f })
		{
			const FStrafeLocomotionResult Res = EvaluateStrafeYawAndBackpedal(Angle, 0.f, bBack);
			CHECK(Res.bBackpedalLegs);
			bBack = Res.bBackpedalLegs;
		}
		{
			const FStrafeLocomotionResult Res = EvaluateStrafeYawAndBackpedal(100.f, 0.f, bBack);
			CHECK_FALSE(Res.bBackpedalLegs);
		}
	}

	TEST_CASE("turn bank roll and acceleration pitch clamp safely and vanish at rest")
	{
		CHECK(ComputeTurnBankRollDeg(360.f, 0.f) == doctest::Approx(0.f));
		CHECK(ComputeTurnBankRollDeg(1000.f, 1.f) == doctest::Approx(MaxBankRollDeg));
		CHECK(ComputeTurnBankRollDeg(-1000.f, 1.f) == doctest::Approx(-MaxBankRollDeg));

		CHECK(ComputeAccelPitchDeg(0.f) == doctest::Approx(0.f));
		CHECK(ComputeAccelPitchDeg(5000.f) == doctest::Approx(MaxAccelPitchDeg));
		CHECK(ComputeAccelPitchDeg(-5000.f) == doctest::Approx(-MaxAccelPitchDeg));
	}

	TEST_CASE("deterministic bone spring converges stably across variable dt [1ms..100ms]")
	{
		for (float Dt : { 0.001f, 0.008333f, 0.016667f, 0.033333f, 0.100f })
		{
			FBoneSpringState S;
			const int Steps = static_cast<int>(std::ceil(1.5f / Dt));
			for (int i = 0; i < Steps; ++i)
			{
				const float Val = StepBoneSpring(S, 10.f, 180.f, 0.75f, Dt, 30.f);
				CHECK(std::isfinite(Val));
				CHECK(std::fabs(Val) <= 30.f);
			}
			CHECK(S.Value == doctest::Approx(10.f).epsilon(0.05));
			CHECK(std::fabs(S.Velocity) < 0.5f);
		}
	}

	TEST_CASE("directional hit recoil impulse overshoots then damps back to rest and rejects NaN")
	{
		FBoneSpringState Recoil;
		ImpulseBoneSpring(Recoil, 260.f);
		float Peak = 0.f;
		for (int i = 0; i < 90; ++i)
		{
			const float Val = StepBoneSpring(Recoil, 0.f, 240.f, 0.52f, 1.f / 60.f, 18.f);
			CHECK(std::isfinite(Val));
			if (Val > Peak)
			{
				Peak = Val;
			}
		}
		CHECK(Peak > 5.f);
		CHECK(Peak <= 18.f);
		CHECK(std::fabs(Recoil.Value) < 0.25f);

		// NaN/Inf protection
		ImpulseBoneSpring(Recoil, std::numeric_limits<float>::quiet_NaN());
		const float Safe = StepBoneSpring(Recoil, std::numeric_limits<float>::infinity(), 240.f, 0.55f, 0.016f, 18.f);
		CHECK(std::isfinite(Safe));
	}
}
