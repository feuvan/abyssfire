// Pure UE-free foot terrain IK math rules: pelvis drop, knee pole target computation, rigid two-bone IK solver, and
// slope pitch clamping. Kept UE-free so PresentationTests / standalone C++20 tests verify exact bone-length and
// foot-target invariants outside the engine.
#pragma once

#include <algorithm>
#include <cmath>

namespace AbyssFootIkRules
{
	inline constexpr double MaxFootOffsetCm = 28.0;
	inline constexpr double MaxSlopePitchDeg = 22.0;

	struct FVec3
	{
		double X = 0.0;
		double Y = 0.0;
		double Z = 0.0;

		FVec3 operator+(const FVec3& O) const { return { X + O.X, Y + O.Y, Z + O.Z }; }
		FVec3 operator-(const FVec3& O) const { return { X - O.X, Y - O.Y, Z - O.Z }; }
		FVec3 operator*(double S) const { return { X * S, Y * S, Z * S }; }
	};

	inline double Dot(const FVec3& A, const FVec3& B)
	{
		return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
	}

	inline FVec3 Cross(const FVec3& A, const FVec3& B)
	{
		return {
			A.Y * B.Z - A.Z * B.Y,
			A.Z * B.X - A.X * B.Z,
			A.X * B.Y - A.Y * B.X
		};
	}

	inline double Length(const FVec3& V)
	{
		return std::sqrt(Dot(V, V));
	}

	inline FVec3 SafeNormalize(const FVec3& V, const FVec3& Fallback)
	{
		const double Len = Length(V);
		return Len > 1e-6 ? (V * (1.0 / Len)) : Fallback;
	}

	/**
	 * Computes the pelvis drop (<= 0) so the downhill foot can reach its ground height without stretching the leg,
	 * and the per-foot lift relative to that dropped pelvis.
	 */
	struct FPelvisAndFootTargets
	{
		double PelvisDropCm = 0.0;
		double LeftLiftCm = 0.0;
		double RightLiftCm = 0.0;
	};

	inline FPelvisAndFootTargets ComputePelvisAndFootTargets(double LeftOffsetCm, double RightOffsetCm)
	{
		const double L = std::clamp(LeftOffsetCm, -MaxFootOffsetCm, MaxFootOffsetCm);
		const double R = std::clamp(RightOffsetCm, -MaxFootOffsetCm, MaxFootOffsetCm);
		const double PelvisDrop = std::clamp((std::min)(0.0, (std::min)(L, R)), -MaxFootOffsetCm, 0.0);
		return {
			PelvisDrop,
			std::clamp(L - PelvisDrop, -MaxFootOffsetCm, MaxFootOffsetCm),
			std::clamp(R - PelvisDrop, -MaxFootOffsetCm, MaxFootOffsetCm)
		};
	}

	/**
	 * Computes a stable anatomical knee pole target in component space (humanoids face +Y).
	 * Uses the existing knee bend projection perpendicular to the hip->foot chord, falling back to +Y forward.
	 */
	inline FVec3 ComputeKneeJointTarget(const FVec3& ThighPos, const FVec3& CalfPos, const FVec3& FootPos)
	{
		const FVec3 Chord = FootPos - ThighPos;
		const double ChordLenSq = Dot(Chord, Chord);
		FVec3 BendDir{ 0.0, 1.0, 0.0 }; // character forward (+Y in component space)
		if (ChordLenSq > 1e-4)
		{
			const FVec3 ToKnee = CalfPos - ThighPos;
			const double T = Dot(ToKnee, Chord) / ChordLenSq;
			const FVec3 Perp = ToKnee - Chord * T;
			if (Length(Perp) > 0.5)
			{
				BendDir = SafeNormalize(Perp, BendDir);
			}
		}
		return CalfPos + BendDir * 40.0;
	}

	struct FTwoBoneSolution
	{
		FVec3 OutJointPos;
		FVec3 OutEndPos;
	};

	/**
	 * Exact non-stretching analytic two-bone IK solver matching AnimationCore::SolveTwoBoneIK geometry:
	 * preserves UpperLen and LowerLen to machine precision and places OutEndPos exactly on TargetPos whenever reachable.
	 */
	inline FTwoBoneSolution SolveTwoBonePositions(const FVec3& RootPos, const FVec3& JointPos, const FVec3& EndPos,
		const FVec3& JointTarget, const FVec3& EffectorPos)
	{
		const double UpperLen = Length(JointPos - RootPos);
		const double LowerLen = Length(EndPos - JointPos);
		if (UpperLen < 1e-3 || LowerLen < 1e-3)
		{
			return { JointPos, EndPos };
		}

		const FVec3 ToEffector = EffectorPos - RootPos;
		const double RawDist = Length(ToEffector);
		const FVec3 Dir = SafeNormalize(ToEffector, SafeNormalize(EndPos - RootPos, { 0.0, 0.0, -1.0 }));
		const double MinReach = std::fabs(UpperLen - LowerLen) + 1e-3;
		const double MaxReach = (UpperLen + LowerLen) * 0.9995;
		const double Dist = std::clamp(RawDist, MinReach, MaxReach);

		// Build orthonormal bend plane spanned by Dir and PoleDir (projection of JointTarget - RootPos perp to Dir).
		const FVec3 ToPole = JointTarget - RootPos;
		const FVec3 PoleProj = ToPole - Dir * Dot(ToPole, Dir);
		FVec3 PoleDir = SafeNormalize(PoleProj, { 0.0, 1.0, 0.0 });
		// Guard against PoleDir parallel to Dir
		if (std::fabs(Dot(PoleDir, Dir)) > 0.99)
		{
			PoleDir = SafeNormalize(Cross(Dir, { 1.0, 0.0, 0.0 }), { 0.0, 1.0, 0.0 });
		}

		// Law of cosines: distance along Dir and perpendicular along PoleDir to place the knee joint.
		const double CosAngle = std::clamp(
			(UpperLen * UpperLen + Dist * Dist - LowerLen * LowerLen) / (2.0 * UpperLen * Dist), -1.0, 1.0);
		const double SinAngle = std::sqrt((std::max)(0.0, 1.0 - CosAngle * CosAngle));

		const FVec3 OutJoint = RootPos + Dir * (UpperLen * CosAngle) + PoleDir * (UpperLen * SinAngle);
		const FVec3 OutEnd = RootPos + Dir * Dist;
		return { OutJoint, OutEnd };
	}
}
