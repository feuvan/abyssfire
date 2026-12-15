#include "UI/Hud/SAbyssHud.h"

#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SOverlay.h"

#include <string>
#include <string_view>
#include <variant>

#include "abyss/data/DataStore.h"
#include "abyss/hero/Buffs.h"
#include "abyss/items/Inventory.h"
#include "abyss/pets/PetSystem.h"
#include "abyss/quests/QuestSystem.h"
#include "abyss/quests/QuestWorld.h"

#include "Framework/AbyssGameInstance.h"
#include "Framework/AbyssText.h"
#include "Input/Touch/SAbyssTouchControls.h"
#include "UI/AbyssUiStyle.h"
#include "UI/Core/AbyssUiDraw.h"
#include "UI/Hud/AbyssHudRules.h"
#include "UI/Hud/AbyssMinimapTexture.h"
#include "UI/Hud/SAbyssHudBottom.h"
#include "UI/Hud/SAbyssHudWidgets.h"
#include "UI/Hud/SAbyssBreachHudOverlay.h"
#include "UI/Hud/SAbyssDebugOverlay.h"
#include "UI/Hud/SAbyssLabyrinthHudOverlay.h"
#include "UI/Hud/SAbyssMinimap.h"
#include "UI/Hud/SAbyssNotices.h"
#include "UI/Widgets/AbyssUiWidgets.h"
#include "World/AbyssSubDungeonRules.h"

void SAbyssHud::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext, const TSharedRef<FAbyssMinimapTexture>& InMinimap)
{
	Ctx = InContext;
	State = MakeShared<FAbyssHudState>();
	MinimapTexture = InMinimap;
	SetVisibility(EVisibility::SelfHitTestInvisible);

	const TSharedRef<FAbyssHudState> StateRef = State.ToSharedRef();
	SAssignNew(Bottom, SAbyssHudBottom, InContext, StateRef);
	SAssignNew(CombatLog, SAbyssCombatLog, InContext);
	SAssignNew(Minimap, SAbyssMinimap, InContext, StateRef, InMinimap).Size(104.f).Rotate(true);
	SAssignNew(Tracker, SAbyssQuestTracker, InContext);
	SAssignNew(TargetFrame, SAbyssTargetFrame, InContext, StateRef);
	SAssignNew(BossBar, SAbyssBossBar, InContext, StateRef);
	SAssignNew(InfoPlate, SAbyssInfoPlate, InContext, StateRef);
	SAssignNew(DodgePlate, SAbyssDodgePlate, InContext, StateRef);
	SAssignNew(Buffs, SAbyssBuffRow, InContext, StateRef);
	SAssignNew(PetMedallion, SAbyssPetMedallion, InContext, StateRef);
	SAssignNew(LabyrinthOverlay, SAbyssLabyrinthHudOverlay, InContext);
	SAssignNew(BreachOverlay, SAbyssBreachHudOverlay, InContext);
	SAssignNew(DebugOverlay, SAbyssDebugOverlay, InContext);
	SAssignNew(Notices, SAbyssNotices, InContext);

	SAssignNew(EmberTowerButtonBox, SBox)
	.Visibility(EVisibility::Collapsed)
	[
		SNew(SAbyssButton, InContext)
		.Text_Lambda([this]()
		{
			return FText::AsCultureInvariant(FString::Printf(TEXT("%s [H]"),
				*Ctx->LocOrStr("ui.emberTower.title", TEXT("Ember Tower"))));
		})
		.Kind(EAbyssButtonKind::Primary)
		.FontPx(11.f)
		.Width(134.f)
		.Height(26.f)
		.OnClicked_Lambda([this]()
		{
			Ctx->PressAction(EAbyssInputAction::PanelEmberTower);
		})
	];

	ChildSlot
	[
		SNew(SOverlay)
		.Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot()
		[
			SAssignNew(Canvas, SConstraintCanvas)
			.Visibility(EVisibility::SelfHitTestInvisible)
		]
		+ SOverlay::Slot()
		[
			LabyrinthOverlay.ToSharedRef()
		]
		+ SOverlay::Slot()
		[
			BreachOverlay.ToSharedRef()
		]
		+ SOverlay::Slot()
		[
			Notices.ToSharedRef()
		]
	];
	RebuildLayout();
}

void SAbyssHud::RebuildLayout()
{
	const bool bTouch = Ctx->IsTouch();
	bLayoutTouch = bTouch;
	State->bTouch = bTouch;
	// A locale change rebuilds the layout: re-read the hotbar names (SyncHero only rebuilds one when its skill changes).
	for (FAbyssHudSkillSlot& SkillSlot : State->Slots)
	{
		SkillSlot.Name = SkillSlot.bBound ? Ctx->SkillName(SkillSlot.SkillId) : FString();
	}
	Canvas->ClearChildren();
	Bottom->RebuildLayout();
	CombatLog->SetTouch(bTouch);
	Tracker->SetTouch(bTouch);
	if (LabyrinthOverlay.IsValid())
	{
		LabyrinthOverlay->MarkDirty();
	}
	if (BreachOverlay.IsValid())
	{
		BreachOverlay->MarkDirty();
	}
	bTrackerDirty = true;

	const auto Place = [this](const TSharedRef<SWidget>& Widget, const FAnchors& Anchors, const FVector2D& Offset, const FVector2D& Alignment)
	{
		Canvas->AddSlot()
			.Anchors(Anchors)
			.Offset(FMargin(static_cast<float>(Offset.X), static_cast<float>(Offset.Y), 0.f, 0.f))
			.Alignment(Alignment)
			.AutoSize(true)
			[
				Widget
			];
	};

	if (!bTouch)
	{
		// save-ui-input 6.2 desktop column, anchored to the edges of wider / taller layouts.
		Place(Bottom.ToSharedRef(), FAnchors(0.5f, 1.f), FVector2D(0.0, 0.0), FVector2D(0.5, 1.0));
		Place(CombatLog.ToSharedRef(), FAnchors(0.f, 1.f), FVector2D(12.0, -12.0), FVector2D(0.0, 1.0));
		Place(DodgePlate.ToSharedRef(), FAnchors(0.f, 0.f), FVector2D(12.0, 12.0), FVector2D(0.0, 0.0));
		Place(EmberTowerButtonBox.ToSharedRef(), FAnchors(0.f, 0.f), FVector2D(178.0, 12.0), FVector2D(0.0, 0.0));
		Place(Buffs.ToSharedRef(), FAnchors(0.f, 0.f), FVector2D(12.0, 44.0), FVector2D(0.0, 0.0));
		Place(DebugOverlay.ToSharedRef(), FAnchors(0.f, 0.f), FVector2D(12.0, 84.0), FVector2D(0.0, 0.0));
		// Immersive v0.40: unified top-center bar layout (BossBar claims Y=12; non-boss TargetFrame docks below at Y=86).
		Canvas->AddSlot()
			.Anchors(FAnchors(0.5f, 0.f))
			.Alignment(FVector2D(0.5, 0.0))
			.AutoSize(true)
			.Offset(TAttribute<FMargin>::CreateLambda([this]()
			{
				const AbyssHudRules::FTopCenterBarLayout Layout =
					AbyssHudRules::EvaluateTopCenterBarLayout(State->bBossBar, State->bTargetFound);
				return FMargin(0.f, Layout.TargetFrameY, 0.f, 0.f);
			}))
			[
				TargetFrame.ToSharedRef()
			];
		Canvas->AddSlot()
			.Anchors(FAnchors(0.5f, 0.f))
			.Alignment(FVector2D(0.5, 0.0))
			.AutoSize(true)
			.Offset(FMargin(0.f, AbyssHudRules::EvaluateTopCenterBarLayout(true, false).BossBarY, 0.f, 0.f))
			[
				BossBar.ToSharedRef()
			];
		Place(InfoPlate.ToSharedRef(), FAnchors(1.f, 0.f), FVector2D(-222.0, 12.0), FVector2D(0.0, 0.0));
		Place(Minimap.ToSharedRef(), FAnchors(1.f, 0.f), FVector2D(-125.0, 77.0), FVector2D(0.0, 0.0));
		Place(PetMedallion.ToSharedRef(), FAnchors(1.f, 0.f), FVector2D(-163.0, 94.0), FVector2D(0.0, 0.0));
		Place(Tracker.ToSharedRef(), FAnchors(1.f, 0.f), FVector2D(-222.0, 204.0), FVector2D(0.0, 0.0));
	}
	else
	{
		// save-ui-input 6.2 touch column: the right side belongs to the skill fan, the top rows to the touch toggles.
		Place(Bottom.ToSharedRef(), FAnchors(0.f, 1.f), FVector2D(0.0, 0.0), FVector2D(0.0, 1.0));
		const FVector2D LogSize = CombatLog->GetDesignSize();
		Place(CombatLog.ToSharedRef(), FAnchors(0.f, 0.f), FVector2D(16.0, CombatLog->IsExpanded() ? 130.0 : 458.0 - LogSize.Y), FVector2D(0.0, 0.0));
		Place(Buffs.ToSharedRef(), FAnchors(0.f, 0.f), FVector2D(16.0, 92.0), FVector2D(0.0, 0.0));
		Place(EmberTowerButtonBox.ToSharedRef(), FAnchors(0.f, 0.f), FVector2D(16.0, 130.0), FVector2D(0.0, 0.0));
		Place(DebugOverlay.ToSharedRef(), FAnchors(0.f, 0.f), FVector2D(16.0, 166.0), FVector2D(0.0, 0.0));
		Place(TargetFrame.ToSharedRef(), FAnchors(0.5f, 0.f), FVector2D(-96.0 + TargetFrameX, 10.0), FVector2D(0.5, 0.0));
		Place(BossBar.ToSharedRef(), FAnchors(0.5f, 0.f), FVector2D(0.0, 48.0), FVector2D(0.5, 0.0));
		Place(InfoPlate.ToSharedRef(), FAnchors(1.f, 0.f), FVector2D(-222.0, 130.0), FVector2D(0.0, 0.0));
		Place(Minimap.ToSharedRef(), FAnchors(1.f, 0.f), FVector2D(-125.0, 205.0), FVector2D(0.0, 0.0));
		Place(Tracker.ToSharedRef(), FAnchors(0.f, 0.f), FVector2D(26.0, 134.0), FVector2D(0.0, 0.0));
	}
}

void SAbyssHud::ToggleCombatLog()
{
	CombatLog->SetExpanded(!CombatLog->IsExpanded());
	if (bLayoutTouch)
	{
		RebuildLayout();
	}
}

void SAbyssHud::OnSessionStarted()
{
	*State = FAbyssHudState();
	State->bTouch = Ctx->IsTouch();
	CombatLog->Clear();
	Notices->Clear();
	if (DebugOverlay.IsValid())
	{
		DebugOverlay->Reset();
	}
	bTrackerDirty = true;
	if (bLayoutTouch != Ctx->IsTouch())
	{
		RebuildLayout();
	}
}

void SAbyssHud::OnSessionEnded()
{
	State->bValid = false;
	Notices->Clear();
	MinimapTexture->Reset();
}

// =====================================================================================================================
// Sync
// =====================================================================================================================

void SAbyssHud::Sync(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame)
{
	const double Now = Ctx->Now();
	const float DeltaSeconds = static_cast<float>(FMath::Clamp(Frame.RealDeltaMs / 1000.0, 0.0, 0.25));
	if (bLayoutTouch != Ctx->IsTouch())
	{
		RebuildLayout();
	}
	State->bCinematic = Snap.cinematic;
	SyncHero(Snap, Now, DeltaSeconds);
	SyncTarget(Snap);
	MinimapTexture->Update(Snap, Now);
	SyncMinimapMarkers(Snap, Now);
	if (bTrackerDirty || Now >= NextTrackerRefresh)
	{
		Tracker->Refresh(Snap, false);
		bTrackerDirty = false;
		NextTrackerRefresh = Now + 0.25;
	}
	if (LabyrinthOverlay.IsValid())
	{
		LabyrinthOverlay->Sync(Snap);
	}
	if (BreachOverlay.IsValid())
	{
		BreachOverlay->Sync(Snap);
	}
	if (DebugOverlay.IsValid())
	{
		DebugOverlay->Sync(Snap, Frame);
	}
	if (EmberTowerButtonBox.IsValid())
	{
		const bool bShowTowerBtn = !Snap.cinematic && (Snap.homesteadView.towerUnlocked || Snap.homesteadView.inTower);
		EmberTowerButtonBox->SetVisibility(bShowTowerBtn ? EVisibility::Visible : EVisibility::Collapsed);
	}
	if (bLayoutTouch)
	{
		PlaceTargetFrame();
	}
	// Immersive v0.40: ambient HUD breathing (peripheral chrome recedes softly out-of-combat and during NPC dialogue).
	{
		const bool bDialogueOpen = (Snap.dialogue != nullptr && Snap.dialogue->open)
			|| (Snap.questCard != nullptr && Snap.questCard->open);
		const bool bInCombat = Snap.hero.inCombat || Snap.hero.target != abyss::kNoEntity || Snap.bossBar.show;
		State->bDialogueOpen = bDialogueOpen;
		if (bInCombat)
		{
			State->CalmSeconds = 0.0;
		}
		else
		{
			State->CalmSeconds += static_cast<double>(DeltaSeconds);
		}
		const float TargetAlpha = AbyssHudRules::EvaluateAmbientHudAlpha(bInCombat, State->CalmSeconds, bDialogueOpen);
		State->AmbientHudAlpha = FMath::FInterpTo(State->AmbientHudAlpha, TargetAlpha, DeltaSeconds, bInCombat ? 12.f : 4.5f);
		if (DodgePlate.IsValid())
		{
			DodgePlate->SetRenderOpacity(State->AmbientHudAlpha);
		}
		if (InfoPlate.IsValid())
		{
			InfoPlate->SetRenderOpacity(FMath::Lerp(0.72f, 1.f, State->AmbientHudAlpha));
		}
		if (Tracker.IsValid())
		{
			Tracker->SetRenderOpacity(bDialogueOpen ? 0.28f : 1.f);
		}
		if (Minimap.IsValid())
		{
			Minimap->SetRenderOpacity(bDialogueOpen ? 0.35f : 1.f);
		}
	}
	State->bValid = true;
}

void SAbyssHud::PlaceTargetFrame()
{
	// world 7.4: at large touch scales the top-left toggle row reaches the target frame: keep the frame right of it.
	const TSharedPtr<SAbyssTouchControls> Controls = TouchControls.Pin();
	double ShiftX = 0.0;
	if (Controls.IsValid() && Controls->IsLayerShown())
	{
		TArray<FSlateRect> Rects;
		Controls->GetOccupiedRects(Rects);
		const FVector2D Size(GetTickSpaceGeometry().GetLocalSize());
		const double FrameLeft = Size.X * 0.5 - 96.0 - 130.0;
		double RowRight = 0.0;
		for (const FSlateRect& Rect : Rects)
		{
			if (Rect.Top < 64.f && Rect.Left < Size.X * 0.5)
			{
				RowRight = FMath::Max(RowRight, static_cast<double>(Rect.Right));
			}
		}
		if (RowRight + 8.0 > FrameLeft)
		{
			ShiftX = RowRight + 8.0 - FrameLeft;
		}
	}
	if (!FMath::IsNearlyEqual(ShiftX, TargetFrameX, 1.0))
	{
		TargetFrameX = ShiftX;
		RebuildLayout();
	}
}

void SAbyssHud::SyncHero(const abyss::Snapshot& Snap, double Now, float DeltaSeconds)
{
	FAbyssHudState& S = *State;
	const abyss::HeroView& Hero = Snap.hero;
	const abyss::DataStore* Data = Ctx->GetData();
	S.Class = Hero.cls;
	S.Hp = Hero.hp;
	S.MaxHp = FMath::Max(1.0, Hero.maxHp);
	S.Mana = Hero.mana;
	S.MaxMana = FMath::Max(1.0, Hero.maxMana);
	const float HpRatio = FMath::Clamp(static_cast<float>(S.Hp / S.MaxHp), 0.f, 1.f);
	const float MpRatio = FMath::Clamp(static_cast<float>(S.Mana / S.MaxMana), 0.f, 1.f);
	if (!S.bValid)
	{
		S.HpLevel = HpRatio;
		S.MpLevel = MpRatio;
	}
	else
	{
		// 6.3: level += (ratio - level) * 0.15 per frame, made frame-rate independent (Q31).
		S.HpLevel = AbyssEase::Approach(S.HpLevel, HpRatio, 0.15f, DeltaSeconds);
		S.MpLevel = AbyssEase::Approach(S.MpLevel, MpRatio, 0.15f, DeltaSeconds);
	}
	S.WavePhase += DeltaSeconds * 2.2f;
	if (S.WavePhase > 1000.f)
	{
		S.WavePhase -= 1000.f;
	}
	S.bDying = Hero.life == abyss::HeroLife::Dying || Hero.hp <= 0.0;
	S.bLowHp = Hero.lowHp;
	if (Notices.IsValid())
	{
		Notices->SetLowHp(S.bLowHp && !S.bDying && !S.bCinematic, HpRatio);
	}
	S.Level = Hero.level;
	S.Exp = Hero.exp;
	S.ExpToNext = FMath::Max<int64>(1, Hero.expToNext);
	S.Gold = Hero.gold;
	S.Embers = Snap.homesteadView.embers;
	S.BreachShards = Hero.breachShards;
	S.FreeStatPoints = Hero.freeStatPoints;
	S.FreeSkillPoints = Hero.freeSkillPoints;
	S.Spirit = Hero.spirit;
	S.SpiritMax = FMath::Max(1.0, Hero.spiritMax);
	S.bResonating = Hero.resonating;
	S.ResonanceRemainingMs = Hero.resonanceRemainingMs;
	S.ComboStep = Hero.comboStep;
	S.ComboPoints = Hero.comboPoints;
	S.MaxComboPoints = FMath::Max(1, Hero.maxComboPoints);
	S.ActiveWeaponSet = Hero.activeWeaponSet;
	S.WeaponArchetype = Hero.weaponArchetype;
	S.bParrying = Hero.parrying;
	S.bShieldGuarding = Hero.shieldGuarding;
	S.bHeavyCharging = Hero.heavyCharging;
	S.HeavyChargeRatio = Hero.heavyChargeRatio;
	S.bRiposteReady = Hero.riposteReady;
	S.bAwakened = Hero.awakened;
	S.AwakenedRemainingMs = Hero.awakenedRemainingMs;
	S.ExecutableTarget = Hero.executableTarget;
	if (Data != nullptr)
	{
		S.SpiritColor = FAbyssUiStyle::Rgb(Data->Classes().spirit.For(Hero.cls).visualColor);
	}

	auto SyncSlot = [&](const abyss::SkillSlotView& View, FAbyssHudSkillSlot& Out)
	{
		const bool bWasCooling = Out.CooldownRemainingMs > 0.0;
		Out.bBound = View.skillIndex >= 0 && !View.skillId.empty();
		Out.SkillIndex = Out.bBound ? View.skillIndex : -1;
		if (Out.SkillId != View.skillId)
		{
			Out.SkillId = View.skillId;
			Out.Name = Out.bBound ? Ctx->SkillName(View.skillId) : FString();
			Out.ReadyFlashTime = -10.0;
		}
		Out.Level = View.level;
		Out.CooldownRemainingMs = View.cooldownRemainingMs;
		Out.CooldownTotalMs = View.cooldownTotalMs;
		Out.bUsable = View.usable;
		Out.bAffordable = View.affordable;
		if (const abyss::SkillDef* Skill = Data && Out.bBound ? Data->FindSkill(View.skillId) : nullptr)
		{
			Out.DamageType = Skill->damageType;
		}
		if (bWasCooling && Out.CooldownRemainingMs <= 0.0 && S.bValid)
		{
			Out.ReadyFlashTime = Now;
		}
	};
	for (int32 Slot = 0; Slot < 6; ++Slot)
	{
		SyncSlot(Hero.hotbar[static_cast<size_t>(Slot)], S.Slots[Slot]);
	}
	SyncSlot(Hero.rmbSkill, S.RmbSlot);
	S.DodgeRemainingMs = Hero.dodgeCooldownRemainingMs;
	S.DodgeTotalMs = Hero.dodgeCooldownMs;
	S.bAutoCombat = Hero.autoCombat;
	S.AutoLoot = Hero.autoLoot;
	S.Potions[0] = Snap.potionSlots[0];
	S.Potions[1] = Snap.potionSlots[1];
	S.bPortaling = Hero.portaling;
	S.PortalProgress = Hero.portalProgress;
	S.PromptKind = Snap.prompt.kind;
	if (Snap.prompt.kind != abyss::InteractKind::SubDungeon)
	{
		S.bPromptNameKnown = false;
	}
	else if (!S.bPromptNameKnown || S.PromptNamePos.x != Snap.prompt.pos.x || S.PromptNamePos.y != Snap.prompt.pos.y)
	{
		// U6 (3D note 13): "enter <name>" - the entrance marker the prompt stands on names its sub-dungeon
		// (data.subDungeon.<target>.name); looked up once per prompt, not per frame.
		S.bPromptNameKnown = true;
		S.PromptNamePos = Snap.prompt.pos;
		S.PromptName.Reset();
		const abyss::WorldMarkerView* Entrance = nullptr;
		double BestSq = 9.0;   // within three tiles of the prompt
		for (const abyss::WorldMarkerView& Marker : Snap.markers)
		{
			const double Dx = Marker.pos.x - Snap.prompt.pos.x;
			const double Dy = Marker.pos.y - Snap.prompt.pos.y;
			if (Marker.kind == abyss::MarkerKind::SubDungeonEntrance && Dx * Dx + Dy * Dy <= BestSq)
			{
				BestSq = Dx * Dx + Dy * Dy;
				Entrance = &Marker;
			}
		}
		const abyss::DataStore* PromptData = Ctx->GetData();
		const abyss::SubDungeonDef* Target = Entrance != nullptr && PromptData != nullptr
			? PromptData->World().FindSubDungeon(Entrance->target) : nullptr;
		const FString Place = Target != nullptr && !Target->nameKey.empty() ? Ctx->LocOrStr(Target->nameKey, TEXT("")) : FString();
		// The labyrinth's verb and the place's own name (AbyssSubDungeonRules::EnterPrompt: the data has no format string).
		S.PromptName = AbyssText::ToFString(AbyssSubDungeonRules::EnterPrompt(
			AbyssText::ToStd(Ctx->LocOrStr("ui.abyss.enter", TEXT("Enter"))), AbyssText::ToStd(Place)));
	}
	S.StatusMask = Hero.statusMask;
	S.AshnumbStacks = Hero.ashnumbStacks;
	S.Buffs.Reset();
	if (Snap.heroBuffs != nullptr)
	{
		for (const abyss::ActiveBuff& Buff : Snap.heroBuffs->Items())
		{
			if (!Buff.ActiveAt(Snap.simNowMs))
			{
				continue;
			}
			FAbyssHudBuff Entry;
			Entry.bStatus = false;
			Entry.Stat = Buff.stat;
			Entry.RemainingMs = Buff.RemainingMs(Snap.simNowMs);
			Entry.DurationMs = Buff.durationMs;
			Entry.Value = Buff.value;
			S.Buffs.Add(Entry);
		}
	}

	// zone / info plate
	if (S.MapId != Snap.zone.mapId)
	{
		S.MapId = Snap.zone.mapId;
	}
	S.ZoneName = Snap.zone.nameKey.empty() ? Ctx->ZoneName(Snap.zone.mapId) : Ctx->NameOr(Snap.zone.nameKey, Snap.zone.mapId);
	S.ZoneLevelMin = Snap.zone.levelMin;
	S.ZoneLevelMax = Snap.zone.levelMax;

	// pets (U6: the medallion once a beast is owned)
	S.bHasPets = Snap.pets != nullptr && !Snap.pets->Owned().empty();
	S.ActivePet.clear();
	S.ActivePetStage = 0;
	if (Snap.pets != nullptr)
	{
		if (const abyss::PetInstance* Active = Snap.pets->Active())
		{
			S.ActivePet = Active->petId;
			S.ActivePetStage = Active->evolved;
		}
	}
	S.bActivePetExhausted = Snap.pet.present && Snap.pet.exhausted;

	// hero position at the interpolated pose and the camera yaw (W4)
	S.HeroPos = abyss::Vec2(Hero.prevPos.x + (Hero.pos.x - Hero.prevPos.x) * Snap.interpolationAlpha,
		Hero.prevPos.y + (Hero.pos.y - Hero.prevPos.y) * Snap.interpolationAlpha);
	S.HeroFacing = Hero.facing;
	if (const UAbyssGameInstance* GameInstance = Ctx->GetGameInstance())
	{
		if (const APlayerController* Controller = GameInstance->GetFirstLocalPlayerController())
		{
			if (Controller->PlayerCameraManager != nullptr)
			{
				S.CameraYawDeg = static_cast<float>(Controller->PlayerCameraManager->GetCameraRotation().Yaw);
			}
		}
	}
}

void SAbyssHud::SyncTarget(const abyss::Snapshot& Snap)
{
	FAbyssHudState& S = *State;
	// 6.7: the frame shows the attack target, else the ring indicator (the lock, else the C14 auto-pick: the nearest alive
	// monster within 8 tiles), so it appears on auto-acquire as the web's TARGET_CHANGED does (third playtest: no frame
	// while trading hits). The auto-pick is named only once a fight is on (AbyssHudRules::IndicatorIsATarget: first Mac
	// run, an idle footman at the camp's edge was the "target" on arrival). It stays hidden for a dead or vanished monster.
	const bool bLocked = Snap.hero.target != abyss::kNoEntity;
	const abyss::EntityId Candidate = bLocked ? Snap.hero.target : Snap.hero.indicator;
	S.Target = abyss::kNoEntity;
	S.bTargetFound = false;
	S.TargetName.Reset();
	if (Candidate != abyss::kNoEntity)
	{
		for (const abyss::MonsterView& Monster : Snap.monsters)
		{
			if (Monster.id == Candidate)
			{
				const bool bFighting = AbyssHudRules::IndicatorIsATarget(Snap.hero.inCombat, Monster.state, Monster.windingUp);
				if (Monster.alive && AbyssHudRules::TargetFrameEntity(Snap.hero.target, Snap.hero.indicator, bFighting) == Candidate)
				{
					S.Target = Candidate;
					S.bTargetFound = true;
					S.TargetHp = Monster.hp;
					S.TargetMaxHp = FMath::Max(1.0, Monster.maxHp);
					S.TargetName = Monster.nameKey.empty() ? Ctx->MonsterName(Monster.defId) : Ctx->NameOr(Monster.nameKey, Monster.defId);
				}
				break;
			}
		}
	}
	S.bBossBar = Snap.bossBar.show;
	if (S.bBossBar)
	{
		S.BossName = Snap.bossBar.nameKey.empty() ? FString() : Ctx->LocStr(Snap.bossBar.nameKey);
		S.BossEpithet = Snap.bossBar.epithetKey.empty() ? FString() : Ctx->LocStr(Snap.bossBar.epithetKey);
		S.BossHp = Snap.bossBar.hp;
		S.BossMaxHp = FMath::Max(1.0, Snap.bossBar.maxHp);
		// 2G stage H (K4): a tick per phase threshold, the entered rows dimmed; none for a boss without a phase table.
		S.BossPhase = Snap.bossBar.phase;
		S.bBossEclipseActive = Snap.eclipse.active;
		S.BossDefId.clear();
		S.BossArtId.clear();
		for (const abyss::MonsterView& Monster : Snap.monsters)
		{
			if (Monster.id == Snap.bossBar.monster)
			{
				S.BossDefId = Monster.defId;
				S.BossArtId = Monster.artId;
				break;
			}
		}
		AbyssHudRules::BossPhaseTicks(Snap.bossBar.phase, Snap.bossBar.phaseThresholdsPct, S.BossPhaseTicks);
	}
	if (AbyssHudRules::ShouldSuppressTargetFrameForBossBar(S.bBossBar, Snap.bossBar.monster, S.Target))
	{
		S.Target = abyss::kNoEntity;
		S.bTargetFound = false;
		S.TargetName.Reset();
	}
}

void SAbyssHud::SyncMinimapMarkers(const abyss::Snapshot& Snap, double Now)
{
	FAbyssMinimapMarkers& M = State->Minimap;
	if (Now < M.NextRefresh)
	{
		return;
	}
	M.NextRefresh = Now + 0.25;   // web refresh: every 250 ms
	M.Monsters.Reset();
	M.Npcs.Reset();
	M.Exits.Reset();
	M.SealedExits.Reset();
	M.Camps.Reset();
	M.QuestAreas.Reset();
	M.ExplorePoints.Reset();
	M.Clues.Reset();
	M.EscortDestinations.Reset();
	M.EscortNpcs.Reset();
	M.DefendTargets.Reset();
	M.GatherNodes.Reset();
	M.BreachFissures.Reset();
	M.LootStars.Reset();

	for (const abyss::GroundItemView& Drop : Snap.groundItems)
	{
		if (Drop.quality == abyss::ItemQuality::Legendary || Drop.quality == abyss::ItemQuality::Set)
		{
			FAbyssMinimapMarkers::FDot Dot;
			Dot.Pos = Drop.pos;
			Dot.Kind = Drop.quality == abyss::ItemQuality::Set ? 1 : 0;
			M.LootStars.Add(Dot);
		}
	}

	for (const abyss::MonsterView& Monster : Snap.monsters)
	{
		if (!Monster.alive)
		{
			continue;
		}
		FAbyssMinimapMarkers::FDot Dot;
		Dot.Pos = Monster.pos;
		Dot.Kind = (Monster.state == abyss::MonsterState::Chase || Monster.state == abyss::MonsterState::Attack) ? 1 : 0;
		M.Monsters.Add(Dot);
	}
	for (const abyss::NpcView& Npc : Snap.npcs)
	{
		if (Npc.marker == abyss::NpcMarker::TurnIn || Npc.marker == abyss::NpcMarker::Available)
		{
			FAbyssMinimapMarkers::FDot Dot;
			Dot.Pos = Npc.pos;
			Dot.Kind = Npc.marker == abyss::NpcMarker::TurnIn ? 1 : 2;
			M.Npcs.Add(Dot);
		}
	}
	for (const abyss::WorldMarkerView& Marker : Snap.markers)
	{
		switch (Marker.kind)
		{
		case abyss::MarkerKind::Exit:
			(Marker.sealed ? M.SealedExits : M.Exits).Add(Marker.pos);
			break;
		case abyss::MarkerKind::Camp: M.Camps.Add(Marker.pos); break;
		case abyss::MarkerKind::Clue: M.Clues.Add(Marker.pos); break;
		case abyss::MarkerKind::GatherNode: M.GatherNodes.Add(Marker.pos); break;
		case abyss::MarkerKind::EscortNpc: M.EscortNpcs.Add(Marker.pos); break;
		case abyss::MarkerKind::DefendTarget: M.DefendTargets.Add(Marker.pos); break;
		case abyss::MarkerKind::BreachFissure:
			if (!Marker.sealed)
			{
				int32 FissureId = FCString::Atoi(*AbyssText::ToFString(Marker.key));
				if (FissureId <= 0)
				{
					FissureId = static_cast<int32>(Marker.id & 0xFFFFu);
				}
				FAbyssMinimapMarkers::FDot Dot;
				Dot.Pos = Marker.pos;
				Dot.Kind = (Snap.breach.active && Snap.breach.fissureId == FissureId) ? 1 : 0;
				M.BreachFissures.Add(Dot);
			}
			break;
		default: break;
		}
	}
	if (Snap.escort != nullptr && Snap.escort->active)
	{
		M.EscortDestinations.Add(Snap.escort->dest.Center());
		if (M.EscortNpcs.Num() == 0)
		{
			M.EscortNpcs.Add(Snap.escort->pos);
		}
	}
	if (Snap.defend != nullptr && Snap.defend->active && M.DefendTargets.Num() == 0)
	{
		M.DefendTargets.Add(Snap.defend->pos);
	}
	// layer 8: per open quest of this zone, its area and unfinished explore locations
	if (Snap.quests != nullptr)
	{
		for (const std::pair<const abyss::QuestDef*, const abyss::QuestProgress*>& Open : Snap.quests->OpenQuests())
		{
			const abyss::QuestDef* Def = Open.first;
			const abyss::QuestProgress* Progress = Open.second;
			if (Def == nullptr || Progress == nullptr || Progress->status != abyss::QuestStatus::Active)
			{
				continue;
			}
			// U6 (K7 objective `zone`): a quest of the surface can send the hero into a sub-dungeon - its area circle is
			// the quest zone's, each explore point the map of its own objective (S7's niche inside the Pit).
			if (Def->hasQuestArea && Def->zone == Snap.zone.mapId)
			{
				FAbyssMinimapMarkers::FArea Area;
				Area.Pos = Def->questArea.Center();
				Area.Radius = Def->questArea.radius;
				Area.bMain = Def->category == abyss::QuestCategory::Main;
				M.QuestAreas.Add(Area);
			}
			for (size_t Index = 0; Index < Def->objectives.size(); ++Index)
			{
				const abyss::QuestObjectiveDef& Objective = Def->objectives[Index];
				const int32 Current = Index < Progress->objectives.size() ? Progress->objectives[Index] : 0;
				if (Objective.type == abyss::ObjectiveType::Explore && Objective.hasLocation && Current < Objective.required
					&& AbyssSubDungeonRules::ObjectiveInMap(Def->zone, Objective.zone, Snap.zone.mapId))
				{
					M.ExplorePoints.Add(Objective.location.Center());
				}
			}
		}
	}
	M.bGuide = Snap.guide.Valid();
	if (M.bGuide)
	{
		M.Guide = Snap.guide.pos;
		M.bGuideTurnIn = Snap.guide.reason == abyss::GuideReason::TurnIn;
	}
}

// =====================================================================================================================
// Events
// =====================================================================================================================

void SAbyssHud::HandleEvent(const abyss::Event& Event, const abyss::Snapshot* Snap)
{
	if (const abyss::EvLog* Log = std::get_if<abyss::EvLog>(&Event))
	{
		CombatLog->AddLine(Log->text, Log->type);
	}
	else if (const abyss::EvBanner* Banner = std::get_if<abyss::EvBanner>(&Event))
	{
		const int32 Min = Snap ? Snap->zone.levelMin : State->ZoneLevelMin;
		const int32 Max = Snap ? Snap->zone.levelMax : State->ZoneLevelMax;
		Notices->ShowBanner(Banner->kind, Banner->title, Banner->subtitle, Min, Max);
	}
	else if (const abyss::EvLevelUp* LevelUp = std::get_if<abyss::EvLevelUp>(&Event))
	{
		Notices->ShowLevelUp(LevelUp->level);
	}
	else if (const abyss::EvItemPicked* Picked = std::get_if<abyss::EvItemPicked>(&Event))
	{
		FString Name;
		if (Snap != nullptr && Snap->inventory != nullptr)
		{
			if (const abyss::ItemInstance* Item = Snap->inventory->FindInBag(Picked->itemUid))
			{
				Name = Ctx->ItemName(*Item);
			}
		}
		if (Name.IsEmpty())
		{
			Name = Ctx->ItemBaseName(Picked->baseId);
		}
		Notices->AddLootNotice(Picked->baseId, Picked->quality, Picked->quantity, Name);
	}
	else if (const abyss::EvAchievementUnlocked* Achievement = std::get_if<abyss::EvAchievementUnlocked>(&Event))
	{
		Notices->ShowAchievement(Achievement->achievementId);
	}
	else if (std::holds_alternative<abyss::EvHeroDied>(Event))
	{
		Notices->ShowDeath(true);
	}
	else if (std::holds_alternative<abyss::EvHeroRespawned>(Event))
	{
		Notices->ShowDeath(false);
	}
	else if (const abyss::EvSkillBuffered* Buffered = std::get_if<abyss::EvSkillBuffered>(&Event))
	{
		const double Now = Ctx->Now();
		const double RemainingMs = Snap ? FMath::Max(0.0, Buffered->expiresAtMs - Snap->simNowMs) : 180.0;
		for (FAbyssHudSkillSlot& Slot : State->Slots)
		{
			if (Slot.SkillId == Buffered->skillId)
			{
				Slot.BufferedUntil = Now + RemainingMs / 1000.0;
			}
		}
		if (State->RmbSlot.SkillId == Buffered->skillId)
		{
			State->RmbSlot.BufferedUntil = Now + RemainingMs / 1000.0;
		}
	}
	else if (std::holds_alternative<abyss::EvQuestUpdate>(Event))
	{
		bTrackerDirty = true;
	}
	else if (const abyss::EvPermanentReward* Reward = std::get_if<abyss::EvPermanentReward>(&Event))
	{
		ShowPermanentReward(*Reward);
	}
	else if (const abyss::EvStoryDecorFocus* Decor = std::get_if<abyss::EvStoryDecorFocus>(&Event))
	{
		if (Notices.IsValid())
		{
			if (Decor->decorId.empty())
			{
				Notices->SetStoryDecorFocus(FString(), FString());
			}
			else if (Decor->showTooltip)
			{
				const FString Name = Ctx->NameOr("data.storyDecor." + Decor->decorId + ".name", Decor->decorId);
				const FString Desc = Ctx->NameOr("data.storyDecor." + Decor->decorId + ".desc", std::string());
				Notices->SetStoryDecorFocus(Name, Desc);
			}
			else
			{
				Notices->SetStoryDecorFocus(FString(), FString());
			}
		}
	}
	else if (const abyss::EvZone* Zone = std::get_if<abyss::EvZone>(&Event))
	{
		if (Zone->phase == abyss::EvZone::Phase::Entered)
		{
			State->Minimap.NextRefresh = 0.0;
			bTrackerDirty = true;
			if (Notices.IsValid())
			{
				Notices->SetStoryDecorFocus(FString(), FString());
			}
		}
	}
}

void SAbyssHud::ShowPermanentReward(const abyss::EvPermanentReward& Reward)
{
	// 2G stage H (K6, AbyssHudRules): "<the quest's permanent name>: Max Life +15" - the title is
	// data.quest.<id>.permanent when the locale has it, else the quest's name; one line per field above 0.
	if (!AbyssHudRules::ShowsRewardToast(Reward))
	{
		return;
	}
	const std::string TitleKey = AbyssHudRules::PermanentRewardTitleKey(Reward.questId,
		[this](std::string_view Key) { return Ctx->HasKey(Key); });
	const FString Title = Ctx->NameOr(TitleKey, Reward.questId);
	const FString Separator = AbyssText::ToFString(AbyssHudRules::RewardLineSeparator);
	FString Rewards;
	for (const AbyssHudRules::FRewardLine& Line : AbyssHudRules::PermanentRewardLines(Reward))
	{
		if (!Rewards.IsEmpty())
		{
			Rewards += Separator;
		}
		Rewards += Ctx->LocArgsOrStr(Line.Key, TEXT("+{n}"), { FAbyssUiContext::Arg("n", static_cast<int64>(Line.Amount)) });
	}
	const FString Text = Ctx->LocArgsOrStr("ui.permanentReward.toast", TEXT("{title}: {rewards}"),
		{ FAbyssUiContext::Arg("title", Title), FAbyssUiContext::Arg("rewards", Rewards) });
	Notices->ShowToast(FText::AsCultureInvariant(Text), Ctx->Style().Colors().GoldBright);
}
