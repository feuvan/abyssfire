// INPUT AGENT FILE. Input half of AAbyssPlayerController (see Framework/AbyssPlayerController.h "input agent region").
//
// Devices -> abyss::Command (save-ui-input.md 5, world-map-nav.md 7, ue58-platform.md 8; DECISIONS C7 / C8 / C14 / I4 /
// P13 / Q6 / S5 / U4 / U6 / W1 / W3 / W8):
//
//   source                                   handling                                      command / request
//   WASD, arrows, left stick, touch joystick IA_Move (polled after input, camera yaw)      CmdSetMoveInput (tile space)
//   LMB / finger on the world                AbyssPicking -> interactable / exit, else     CmdInteract / CmdPickUp /
//                                            free-aim 3A combo (or Classic Click-to-Move)  CmdPrimaryAttack / CmdPointerPress
//   LMB / finger held after a ground press   3A combo cadence or Classic hold re-pick      CmdPrimaryAttack / CmdPointerHold
//   RMB, touch parry/heavy button            tap (<220 ms) parry; hold (>=220 ms) heavy    CmdParry / CmdHeavyAttack
//   R, touch awaken button                   IA_ActivateSpirit                             CmdActivateSpirit
//   X, touch swap button                     IA_SwapWeaponSet                              CmdSwapWeaponSet
//   B, D-pad down, touch portal              IA_TownPortal                                 CmdTownPortal
//   1-6, A X Y RB L3 R3, skill buttons       IA_Skill1..6 (KBM key: monster + tile under   CmdCastSkill
//                                            the cursor; pad / touch: stick; C14)
//   Space, B, dodge button                   IA_Dodge (move direction, else facing C8)     CmdDodge
//   T, LB, LOCK                              IA_TargetCycle                                CmdCycleTarget
//   Tab, D-pad up / right, toggles           IA_ToggleAuto / IA_AutoLootCycle              CmdToggleAutoCombat / Cycle...
//   F, RT, Talk / Use button                 IA_Interact (Execute when executableTarget)   CmdExecute / CmdInteract
//   Q / E, LT / D-pad left, potion buttons   IA_PotionHp / IA_PotionMp (suppressed w/ Alt) CmdUsePotion
//   MMB drag, Alt+Q/E, right stick X, Home   camera rig orbit & cursor aim lead            AddOrbitInput / ResetOrbitToHome / SetAimLeadOffset
//   I C K J M V O P, View, panel squares     IA_Panel_* (U6: P only with a beast)          UI request TogglePanel
//   Space / Enter / LMB / A / tap in a beat  IA_StoryAdvance (IMC_Story)                   UI request StoryAdvance
//   Esc / Start / Android back in a beat     IA_StorySkip (IMC_Story)                      UI request StorySkip
//   Esc / Start / Android back               IA_Back                                       IAbyssUiRoot::HandleBack (U4)
//   wheel, pinch, right stick Y              camera rig                                    AAbyssCameraRig::AddZoomInput
//
// The core rejects hero commands while Snapshot::inputBlocked or Dying (D13, U7, 5.1.1); the only states repaired here
// are the "stop" commands such a block may have swallowed (zero move input, hold release), re-sent when it lifts.
#include "Framework/AbyssPlayerController.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InputComponent.h"
#include "EngineUtils.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Layout/WidgetPath.h"
#include "Misc/App.h"
#include "Widgets/SViewport.h"

#include "abyss/base/Math.h"
#include "abyss/pets/PetSystem.h"
#include "abyss/sim/Commands.h"
#include "abyss/sim/Snapshot.h"

#include "Camera/AbyssCameraRig.h"
#include "Framework/AbyssGameInstance.h"
#include "Framework/AbyssUiRoot.h"
#include "Input/AbyssInputConfig.h"
#include "Input/AbyssInputMath.h"
#include "Input/AbyssInputSubsystem.h"
#include "Input/AbyssPicking.h"

namespace
{
	// Mapping-context bits of AAbyssPlayerController::AbyssAppliedContexts.
	constexpr uint8 AbyssPcInput_CtxGlobal = 1u << 0;
	constexpr uint8 AbyssPcInput_CtxMenuPad = 1u << 1;
	constexpr uint8 AbyssPcInput_CtxKbm = 1u << 2;
	constexpr uint8 AbyssPcInput_CtxPad = 1u << 3;
	constexpr uint8 AbyssPcInput_CtxStory = 1u << 4;

	// Pointer ids of CmdPointerPress / CmdPointerHold: the mouse is 0, fingers 1 + ETouchIndex.
	constexpr int32 AbyssPcInput_MousePointerId = 0;

	int32 AbyssPcInput_TouchPointerId(ETouchIndex::Type Finger)
	{
		return 1 + static_cast<int32>(Finger);
	}

	// Pick slop around projected actor bounds, Slate units (converted with the DPI scale): a finger is wide.
	constexpr float AbyssPcInput_MouseSlopSlate = 4.0f;
	constexpr float AbyssPcInput_TouchSlopSlate = 14.0f;
	// Gamepad right stick Y at full deflection, in wheel notches per second (the rig clamps to W1's 0.75 .. 1.25).
	constexpr double AbyssPcInput_ZoomStickNotchesPerSecond = 6.0;
	// 3A RMB tap (< 220 ms) -> Parry, hold (>= 220 ms) -> Charged Heavy / Shield Guard.
	constexpr double AbyssPcInput_RmbHoldThresholdMs = 220.0;
	constexpr double AbyssPcInput_RmbRefreshIntervalSec = 0.14;
	constexpr double AbyssPcInput_RmbSkillRepeatSec = 0.10;
	constexpr double AbyssPcInput_LmbComboRepeatSec = 0.12;
	// 3A camera orbit speeds (MMB drag deg/px, Alt+Q/E deg/s, right-stick X deg/s).
	constexpr double AbyssPcInput_OrbitDragDegPerPx = 0.35;
	constexpr double AbyssPcInput_OrbitKeyDegPerSec = 120.0;
	constexpr double AbyssPcInput_OrbitStickDegPerSec = 140.0;
	// Tile proximity around an Exit / SubDungeonEntrance where LMB still clicks-to-walk/enter.
	constexpr double AbyssPcInput_ExitClickRadiusTiles = 1.5;

	const FIntPoint AbyssPcInput_NoTile(MIN_int32, MIN_int32);

	FIntPoint AbyssPcInput_RoundedTile(const abyss::Vec2& Tile)
	{
		const abyss::TilePos Rounded = abyss::RoundToTile(Tile);
		return FIntPoint(Rounded.col, Rounded.row);
	}

	// Discrete actions handled by HandleAbyssActionStarted (Started = the press edge, web JustDown semantics).
	constexpr EAbyssInputAction AbyssPcInput_DiscreteActions[] = {
		EAbyssInputAction::Back,
		EAbyssInputAction::StoryAdvance,
		EAbyssInputAction::StorySkip,
		EAbyssInputAction::Skill1,
		EAbyssInputAction::Skill2,
		EAbyssInputAction::Skill3,
		EAbyssInputAction::Skill4,
		EAbyssInputAction::Skill5,
		EAbyssInputAction::Skill6,
		EAbyssInputAction::SkillRmb,
		EAbyssInputAction::Dodge,
		EAbyssInputAction::TargetCycle,
		EAbyssInputAction::ToggleAutoCombat,
		EAbyssInputAction::CycleAutoLoot,
		EAbyssInputAction::TownPortal,
		EAbyssInputAction::Interact,
		EAbyssInputAction::PotionHp,
		EAbyssInputAction::PotionMp,
		EAbyssInputAction::ActivateSpirit,
		EAbyssInputAction::SwapWeaponSet,
		EAbyssInputAction::OrbitReset,
		EAbyssInputAction::PanelInventory,
		EAbyssInputAction::PanelCharacter,
		EAbyssInputAction::PanelSkills,
		EAbyssInputAction::PanelQuestLog,
		EAbyssInputAction::PanelWorldMap,
		EAbyssInputAction::PanelAchievements,
		EAbyssInputAction::PanelSettings,
		EAbyssInputAction::PanelPets,
		EAbyssInputAction::PanelEmberTower,
		EAbyssInputAction::ToggleCombatLog,
		EAbyssInputAction::ToggleDebugHud,
	};
}

// =====================================================================================================================
// Setup / lifetime
// =====================================================================================================================

void AAbyssPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* EnhancedComponent = Cast<UEnhancedInputComponent>(InputComponent);
	if (EnhancedComponent == nullptr)
	{
		UE_LOG(LogAbyssInput, Error,
			TEXT("PlayerController input component is not a UEnhancedInputComponent: check DefaultInputComponentClass in Config/DefaultInput.ini"));
		return;
	}
	if (AbyssInputConfig == nullptr)
	{
		if (UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem())
		{
			AbyssInputConfig = InputSubsystem->GetConfig();
		}
	}
	const UAbyssInputConfig* ActionConfig = AbyssInputConfig;
	if (ActionConfig == nullptr || !ActionConfig->IsBuilt())
	{
		UE_LOG(LogAbyssInput, Error, TEXT("UAbyssInputSubsystem has no built input config: no input bindings"));
		return;
	}
	if (AbyssBoundInputComponent.Get() == EnhancedComponent)
	{
		return;   // already bound (SetupInputComponent can run again on input-system re-initialisation)
	}
	AbyssBoundInputComponent = EnhancedComponent;

	for (const EAbyssInputAction ActionId : AbyssPcInput_DiscreteActions)
	{
		if (const UInputAction* Action = ActionConfig->GetAction(ActionId))
		{
			EnhancedComponent->BindAction(Action, ETriggerEvent::Started, this, &ThisClass::HandleAbyssActionStarted, ActionId);
		}
	}
	if (const UInputAction* ClickAction = ActionConfig->GetAction(EAbyssInputAction::Click))
	{
		EnhancedComponent->BindAction(ClickAction, ETriggerEvent::Started, this, &ThisClass::HandleAbyssClickStarted);
		EnhancedComponent->BindAction(ClickAction, ETriggerEvent::Completed, this, &ThisClass::HandleAbyssClickCompleted);
	}
	if (const UInputAction* AltClickAction = ActionConfig->GetAction(EAbyssInputAction::AltClick))
	{
		EnhancedComponent->BindAction(AltClickAction, ETriggerEvent::Started, this, &ThisClass::HandleAbyssAltClickStarted);
		EnhancedComponent->BindAction(AltClickAction, ETriggerEvent::Completed, this, &ThisClass::HandleAbyssAltClickCompleted);
	}
	if (const UInputAction* ParryHeavyAction = ActionConfig->GetAction(EAbyssInputAction::ParryHeavy))
	{
		EnhancedComponent->BindAction(ParryHeavyAction, ETriggerEvent::Started, this, &ThisClass::HandleAbyssParryHeavyStarted);
		EnhancedComponent->BindAction(ParryHeavyAction, ETriggerEvent::Completed, this, &ThisClass::HandleAbyssParryHeavyCompleted);
	}
	// Analog actions are polled after the input tick (GetBoundActionValue): movement, wheel zoom, stick zoom, orbit stick.
	for (const EAbyssInputAction ActionId : { EAbyssInputAction::Move, EAbyssInputAction::Zoom, EAbyssInputAction::ZoomStick,
		EAbyssInputAction::OrbitStick })
	{
		if (const UInputAction* Action = ActionConfig->GetAction(ActionId))
		{
			EnhancedComponent->BindActionValue(Action);
		}
	}
	// World touches (Slate controls claim theirs with FReply::Handled, so only world fingers arrive here, ue58 8.3).
	// UEnhancedInputComponent deletes BindTouch; the base UInputComponent binding is still processed by the player input.
	UInputComponent* TouchComponent = EnhancedComponent;
	TouchComponent->BindTouch(IE_Pressed, this, &ThisClass::HandleAbyssTouchPressed);
	TouchComponent->BindTouch(IE_Repeat, this, &ThisClass::HandleAbyssTouchMoved);
	TouchComponent->BindTouch(IE_Released, this, &ThisClass::HandleAbyssTouchReleased);
}

void AAbyssPlayerController::InitAbyssInput()
{
	if (AbyssInputConfig == nullptr)
	{
		if (UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem())
		{
			AbyssInputConfig = InputSubsystem->GetConfig();
		}
	}
	FMemory::Memzero(AbyssInjectedSource, sizeof(AbyssInjectedSource));
	AbyssAppliedContexts = 0;
	AbyssWorldTouches.Reset();
	bAbyssPinching = false;
	bAbyssMouseHold = false;
	bAbyssLmbAttackHold = false;
	bAbyssRmbDown = false;
	bAbyssRmbSkillHold = false;
	bAbyssRmbFromTouch = false;
	bAbyssRmbHeavyStarted = false;
	bAbyssMmbDragging = false;
	ResetAbyssMovementState();
}

void AAbyssPlayerController::ShutdownAbyssInput()
{
	CancelAbyssWorldPointers();
	ClearAbyssHover();
	ResetAbyssMovementState();
	if (UEnhancedInputLocalPlayerSubsystem* EnhancedSubsystem = GetAbyssEnhancedInputSubsystem())
	{
		if (const UAbyssInputConfig* ActionConfig = AbyssInputConfig)
		{
			const UInputMappingContext* Contexts[] = {
				ActionConfig->GetGlobalContext(), ActionConfig->GetMenuPadContext(), ActionConfig->GetKeyboardMouseContext(),
				ActionConfig->GetGamepadContext(), ActionConfig->GetStoryContext(),
			};
			for (const UInputMappingContext* Context : Contexts)
			{
				if (Context != nullptr && EnhancedSubsystem->HasMappingContext(Context))
				{
					EnhancedSubsystem->RemoveMappingContext(Context);
				}
			}
		}
	}
	AbyssAppliedContexts = 0;
	AbyssCameraRig.Reset();
	AbyssInputConfig = nullptr;
}

void AAbyssPlayerController::OnAbyssInputContextChanged(EAbyssAppState NewState, bool bTouch)
{
	const bool bStateChanged = NewState != AbyssInputAppState;
	const bool bLayoutChanged = bTouch != bAbyssTouchLayout;
	if (bStateChanged || bLayoutChanged)
	{
		// Release while the old state is still current (the release may still reach the running session).
		CancelAbyssWorldPointers();
		ClearAbyssHover();
	}
	AbyssInputAppState = NewState;
	bAbyssTouchLayout = bTouch;
	if (bStateChanged)
	{
		ResetAbyssMovementState();
	}
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	RefreshAbyssMappingContexts(Snap != nullptr && Snap->cinematic);
}

void AAbyssPlayerController::RefreshAbyssMappingContexts(bool bStoryActive)
{
	const UAbyssInputConfig* ActionConfig = AbyssInputConfig;
	UEnhancedInputLocalPlayerSubsystem* EnhancedSubsystem = GetAbyssEnhancedInputSubsystem();
	if (ActionConfig == nullptr || EnhancedSubsystem == nullptr)
	{
		return;   // retried every tick until the local player and the config exist
	}
	uint8 Wanted = AbyssPcInput_CtxGlobal;
	if (AbyssInputAppState == EAbyssAppState::MainMenu)
	{
		Wanted |= AbyssPcInput_CtxMenuPad;
	}
	else if (AbyssInputAppState == EAbyssAppState::InGame)
	{
		// The keyboard context stays on in the touch layout too (tablet keyboards, -abysstouch testing).
		Wanted |= AbyssPcInput_CtxKbm | AbyssPcInput_CtxPad;
		if (bStoryActive)
		{
			Wanted |= AbyssPcInput_CtxStory;
		}
	}
	if (Wanted == AbyssAppliedContexts)
	{
		return;
	}

	struct FAbyssContextEntry
	{
		uint8 Bit;
		const UInputMappingContext* Context;
		int32 Priority;
	};
	const FAbyssContextEntry Entries[] = {
		{ AbyssPcInput_CtxGlobal, ActionConfig->GetGlobalContext(), UAbyssInputConfig::PriorityGlobal },
		{ AbyssPcInput_CtxMenuPad, ActionConfig->GetMenuPadContext(), UAbyssInputConfig::PriorityGlobal },
		{ AbyssPcInput_CtxKbm, ActionConfig->GetKeyboardMouseContext(), UAbyssInputConfig::PriorityGameplay },
		{ AbyssPcInput_CtxPad, ActionConfig->GetGamepadContext(), UAbyssInputConfig::PriorityGameplay },
		{ AbyssPcInput_CtxStory, ActionConfig->GetStoryContext(), UAbyssInputConfig::PriorityStory },
	};
	for (const FAbyssContextEntry& Entry : Entries)
	{
		if (Entry.Context == nullptr)
		{
			continue;
		}
		const bool bWant = (Wanted & Entry.Bit) != 0;
		const bool bHas = EnhancedSubsystem->HasMappingContext(Entry.Context);
		if (bWant && !bHas)
		{
			// Keep held WASD keys alive when gameplay KBM context attaches/refreshes; keep ignore-until-release on
			// IMC_Story so the key that closed a story beat never double-fires Space/LMB.
			FModifyContextOptions Options;
			Options.bIgnoreAllPressedKeysUntilRelease = (Entry.Bit != AbyssPcInput_CtxKbm);
			EnhancedSubsystem->AddMappingContext(Entry.Context, Entry.Priority, Options);
		}
		else if (!bWant && bHas)
		{
			EnhancedSubsystem->RemoveMappingContext(Entry.Context);
		}
	}
	AbyssAppliedContexts = Wanted;
}

// =====================================================================================================================
// Per frame
// =====================================================================================================================

void AAbyssPlayerController::PreProcessInput(const float DeltaTime, const bool bGamePaused)
{
	Super::PreProcessInput(DeltaTime, bGamePaused);
	if (AbyssInputAppState != EAbyssAppState::InGame || AbyssInputConfig == nullptr)
	{
		return;
	}
	// Touch joystick -> IA_Move, injected before Enhanced Input evaluates this frame (ue58-platform.md 8.2) so it sums with
	// the keys / stick like any other mapping. The widget publishes screen space with Y down; IA_Move is Y up.
	const UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem();
	if (InputSubsystem == nullptr || !InputSubsystem->IsVirtualStickActive())
	{
		return;
	}
	const FVector2D Stick = InputSubsystem->GetVirtualStick();
	if (Stick.IsNearlyZero())
	{
		return;
	}
	UEnhancedInputLocalPlayerSubsystem* EnhancedSubsystem = GetAbyssEnhancedInputSubsystem();
	const UInputAction* MoveAction = AbyssInputConfig->GetAction(EAbyssInputAction::Move);
	if (EnhancedSubsystem != nullptr && MoveAction != nullptr)
	{
		EnhancedSubsystem->InjectInputForAction(MoveAction, FInputActionValue(FVector2D(Stick.X, -Stick.Y)), {}, {});
	}
}

void AAbyssPlayerController::PostProcessInput(const float DeltaTime, const bool bGamePaused)
{
	Super::PostProcessInput(DeltaTime, bGamePaused);
	// Injected presses were handled during this evaluation (or swallowed, e.g. the key was already held): forget their
	// sources so a later real key press is not mistaken for a HUD / touch press.
	FMemory::Memzero(AbyssInjectedSource, sizeof(AbyssInjectedSource));
}

void AAbyssPlayerController::TickAbyssInput(float DeltaTime)
{
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	const bool bStoryActive = Snap != nullptr && Snap->cinematic;
	RefreshAbyssMappingContexts(bStoryActive);
	if (Snap == nullptr)
	{
		ClearAbyssHover();
		return;
	}

	// The input block (frozen world, modal panel, U7) lifted: the core may have rejected a "stop" sent meanwhile.
	const bool bBlocked = Snap->inputBlocked;
	if (bAbyssWasInputBlocked && !bBlocked)
	{
		bAbyssMoveResyncPending = true;
		if (AbyssLastReleasedPointer != INDEX_NONE)
		{
			SubmitCommand(abyss::CmdPointerHold{abyss::Vec2(), AbyssLastReleasedPointer, false});
			AbyssLastReleasedPointer = INDEX_NONE;
		}
	}
	bAbyssWasInputBlocked = bBlocked;

	if (bStoryActive)
	{
		// A beat clears hold-to-move in the core (D13 F1); world pointers start fresh after it.
		if (bAbyssMouseHold || AbyssWorldTouches.Num() > 0)
		{
			CancelAbyssWorldPointers();
		}
		ClearAbyssHover();
	}

	TickAbyssMovement(*Snap);
	if (!bStoryActive)
	{
		TickAbyssZoom(DeltaTime);
		TickAbyssOrbitAndAimLead(*Snap, DeltaTime);
		TickAbyssRmb(*Snap);
		TickAbyssHolds(*Snap);
		TickAbyssHover(*Snap);
	}
	else if (AAbyssCameraRig* Rig = FindAbyssCameraRig())
	{
		Rig->SetAimLeadOffset(FVector2D::ZeroVector, 0.f);
	}
}

void AAbyssPlayerController::TickAbyssMovement(const abyss::Snapshot& Snap)
{
	// S5 / save-ui-input 5.2: screen-space direction -> tile direction with the live camera yaw, magnitude dropped (Q15).
	// Re-sent every frame while held (the web reads the keys every frame; a freeze or a zone entry clears the core's
	// direct input), zero once on release and again when an input block lifts.
	const FVector2D RawMove = GetAbyssMoveInput();
	if (!RawMove.IsNearlyZero(1.0e-4) && !Snap.inputBlocked && !Snap.cinematic && FSlateApplication::IsInitialized())
	{
		// After clicking any Slate panel/button, ensure keyboard focus returns to the viewport once gameplay resumes.
		FSlateApplication& SlateApp = FSlateApplication::Get();
		const TSharedPtr<SViewport> ViewportWidget = SlateApp.GetGameViewport();
		if (ViewportWidget.IsValid() && SlateApp.GetKeyboardFocusedWidget() != ViewportWidget)
		{
			SlateApp.SetAllUserFocusToGameViewport();
		}
	}
	const abyss::Vec2 Direction = AbyssInputMath::ScreenInputToTileDir(RawMove, GetAbyssCameraYaw());
	if (Direction.LengthSq() > 0.0)
	{
		SubmitCommand(abyss::CmdSetMoveInput{Direction, /*screenSpace*/ false});
		bAbyssMoveSentNonZero = true;
		bAbyssMoveResyncPending = false;
	}
	else if (bAbyssMoveSentNonZero || bAbyssMoveResyncPending)
	{
		SubmitCommand(abyss::CmdSetMoveInput{abyss::Vec2(), /*screenSpace*/ false});
		bAbyssMoveSentNonZero = false;
		bAbyssMoveResyncPending = false;
	}
}

void AAbyssPlayerController::TickAbyssZoom(float DeltaTime)
{
	const UEnhancedInputComponent* EnhancedComponent = Cast<UEnhancedInputComponent>(InputComponent);
	const UAbyssInputConfig* ActionConfig = AbyssInputConfig;
	if (EnhancedComponent == nullptr || ActionConfig == nullptr)
	{
		return;
	}
	double Notches = 0.0;
	if (const UInputAction* WheelAction = ActionConfig->GetAction(EAbyssInputAction::Zoom))
	{
		Notches += EnhancedComponent->GetBoundActionValue(WheelAction).Get<float>();   // +1 per notch up = zoom in
	}
	if (const UInputAction* StickAction = ActionConfig->GetAction(EAbyssInputAction::ZoomStick))
	{
		// Real (undilated) frame time: zoom speed does not follow the S6 slow motion.
		const double RealDeltaSeconds = FMath::Min(FApp::GetDeltaTime(), 0.1);
		Notches += EnhancedComponent->GetBoundActionValue(StickAction).Get<float>() * AbyssPcInput_ZoomStickNotchesPerSecond
			* RealDeltaSeconds;
	}
	if (!FMath::IsNearlyZero(Notches))
	{
		ApplyAbyssZoom(static_cast<float>(Notches));
	}
}

void AAbyssPlayerController::TickAbyssHolds(const abyss::Snapshot& Snap)
{
	if (bAbyssLmbAttackHold)
	{
		if (!IsInputKeyDown(EKeys::LeftMouseButton) || Snap.inputBlocked)
		{
			bAbyssLmbAttackHold = false;
		}
		else
		{
			const double NowSec = FPlatformTime::Seconds();
			if (NowSec - AbyssLmbLastAttackSec >= AbyssPcInput_LmbComboRepeatSec && IsAbyssCursorOverWorld())
			{
				FVector2D MousePosition;
				if (GetAbyssMouseViewportPosition(MousePosition))
				{
					abyss::Vec2 GroundTile;
					bool bHasPoint = PickAbyssGroundTile(MousePosition, Snap, GroundTile);
					const FAbyssPickResult HoveredMonster =
						AbyssPicking::PickMonster(*this, MousePosition, AbyssPcInput_MouseSlopSlate * GetUiDpiScale());
					abyss::Vec2 TargetPoint = bHasPoint ? GroundTile : Snap.hero.pos;
					if (HoveredMonster.IsValid())
					{
						TargetPoint = HoveredMonster.Tile;
						bHasPoint = true;
					}
					abyss::Vec2 AimDir = bHasPoint ? (TargetPoint - Snap.hero.pos) : Snap.hero.facing;
					if (AimDir.LengthSq() > 1e-12)
					{
						AimDir = AimDir.Normalized();
					}
					SubmitCommand(abyss::CmdPrimaryAttack{ AimDir, bHasPoint, TargetPoint,
						HoveredMonster.IsValid() ? HoveredMonster.Id : abyss::kNoEntity });
					AbyssLmbLastAttackSec = NowSec;
				}
			}
		}
	}

	if (bAbyssMouseHold)
	{
		FVector2D MousePosition;
		if (!IsInputKeyDown(EKeys::LeftMouseButton))
		{
			EndAbyssMouseHold();   // the release event was missed (focus loss, capture lost)
		}
		else if (GetAbyssMouseViewportPosition(MousePosition))
		{
			UpdateAbyssHold(MousePosition, AbyssPcInput_MousePointerId, AbyssMouseHoldTile);
		}
	}

	for (int32 TouchIndex = AbyssWorldTouches.Num() - 1; TouchIndex >= 0; --TouchIndex)
	{
		FAbyssWorldTouch& WorldTouch = AbyssWorldTouches[TouchIndex];
		float TouchX = 0.0f;
		float TouchY = 0.0f;
		bool bPressed = false;
		GetInputTouchState(WorldTouch.Finger, TouchX, TouchY, bPressed);
		if (!bPressed)
		{
			// The release never reached the binding (app deactivated, touch cancelled): end it here.
			if (WorldTouch.bHolding)
			{
				ReleaseAbyssHold(AbyssPcInput_TouchPointerId(WorldTouch.Finger));
			}
			AbyssWorldTouches.RemoveAt(TouchIndex);
			continue;
		}
		if (WorldTouch.bHolding && !WorldTouch.bInert)
		{
			// The camera follows the hero: re-pick under the (possibly still) finger every frame (world 7.2).
			UpdateAbyssHold(WorldTouch.Position, AbyssPcInput_TouchPointerId(WorldTouch.Finger), WorldTouch.LastHoldTile);
		}
	}
	if (AbyssWorldTouches.Num() < 2)
	{
		bAbyssPinching = false;
	}
}

void AAbyssPlayerController::TickAbyssHover(const abyss::Snapshot& Snap)
{
	UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem();
	const bool bFakingTouch = FSlateApplication::IsInitialized() && FSlateApplication::Get().IsFakingTouchEvents();
	if (InputSubsystem == nullptr || bAbyssTouchLayout || bFakingTouch
		|| InputSubsystem->GetLastInputDevice() != EAbyssInputDevice::KeyboardMouse)
	{
		ClearAbyssHover();
		return;
	}
	FVector2D MousePosition;
	if (!GetAbyssMouseViewportPosition(MousePosition) || !IsAbyssCursorOverWorld())
	{
		ClearAbyssHover();
		return;
	}
	const FAbyssPickResult Pick = AbyssPicking::PickEntity(*this, MousePosition, AbyssPcInput_MouseSlopSlate * GetUiDpiScale());
	InputSubsystem->SetHoveredEntity(Pick.Id);
	switch (Pick.Action)
	{
	case EAbyssPickAction::Attack:
		// Like the web (monsters are not interactive objects there): the arrow stays; the hovered monster's highlight
		// shows the target.
		CurrentMouseCursor = DefaultMouseCursor;
		break;
	case EAbyssPickAction::Interact:
	case EAbyssPickAction::PickUp:
	case EAbyssPickAction::WalkTo:
		CurrentMouseCursor = EMouseCursor::Hand;
		break;
	case EAbyssPickAction::None:
		CurrentMouseCursor = DefaultMouseCursor;
		break;
	}
}

void AAbyssPlayerController::ClearAbyssHover()
{
	if (UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem())
	{
		InputSubsystem->SetHoveredEntity(abyss::kNoEntity);
	}
	CurrentMouseCursor = DefaultMouseCursor;
}

void AAbyssPlayerController::ResetAbyssMovementState()
{
	bAbyssMoveSentNonZero = false;
	bAbyssMoveResyncPending = false;
	bAbyssWasInputBlocked = false;
	AbyssLastReleasedPointer = INDEX_NONE;
}

// =====================================================================================================================
// Discrete actions
// =====================================================================================================================

void AAbyssPlayerController::InjectAbyssPress(EAbyssInputAction Action, EAbyssInputDevice Device)
{
	const UAbyssInputConfig* ActionConfig = AbyssInputConfig;
	const UInputAction* InputAction = ActionConfig != nullptr ? ActionConfig->GetAction(Action) : nullptr;
	UEnhancedInputLocalPlayerSubsystem* EnhancedSubsystem = GetAbyssEnhancedInputSubsystem();
	if (InputAction == nullptr || EnhancedSubsystem == nullptr)
	{
		UE_LOG(LogAbyssInput, Verbose, TEXT("InjectAbyssPress(%s): no input action / Enhanced Input subsystem"),
			AbyssInputActionName(Action));
		return;
	}
	const int32 ActionIndex = static_cast<int32>(Action);
	if (ActionIndex >= 0 && ActionIndex < AbyssInputActionCount)
	{
		AbyssInjectedSource[ActionIndex] = static_cast<uint8>(1 + static_cast<uint8>(Device));
	}
	EnhancedSubsystem->InjectInputForAction(InputAction, FInputActionValue(true), {}, {});
}

void AAbyssPlayerController::HandleAbyssActionStarted(EAbyssInputAction Action)
{
	const int32 ActionIndex = static_cast<int32>(Action);
	uint8 InjectedSource = 0;
	if (ActionIndex >= 0 && ActionIndex < AbyssInputActionCount)
	{
		InjectedSource = AbyssInjectedSource[ActionIndex];
		AbyssInjectedSource[ActionIndex] = 0;
	}
	const bool bFromInjection = InjectedSource != 0;
	UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem();
	// A key press: the Slate pre-processor already reported its device (it runs before the viewport routes the key).
	const EAbyssInputDevice Device = bFromInjection ? static_cast<EAbyssInputDevice>(InjectedSource - 1)
		: (InputSubsystem != nullptr ? InputSubsystem->GetLastInputDevice() : EAbyssInputDevice::KeyboardMouse);
	UAbyssGameInstance* AbyssGame = GetAbyssGameInstance();

	// ---- flow: any app state ----
	if (Action == EAbyssInputAction::Back)
	{
		// U4: close the top panel, else open the system menu (the UI decides; C12 blocks the menu while Dying).
		IAbyssUiRoot* UiRoot = AbyssGame != nullptr ? AbyssGame->GetUiRoot() : nullptr;
		if (UiRoot == nullptr || !UiRoot->HandleBack())
		{
			UE_LOG(LogAbyssInput, Verbose, TEXT("Back not consumed (no UI root or nothing to close)"));
		}
		return;
	}
	if (Action == EAbyssInputAction::ToggleDebugHud)
	{
		if (AbyssGame != nullptr)
		{
			FAbyssUserSettings Updated = AbyssGame->GetUserSettings();
			Updated.bShowDebugHud = !Updated.bShowDebugHud;
			AbyssGame->ApplyUserSettings(Updated);
		}
		return;
	}
	if (Action == EAbyssInputAction::StoryAdvance || Action == EAbyssInputAction::StorySkip)
	{
		if (InputSubsystem != nullptr && AbyssInputAppState == EAbyssAppState::InGame)
		{
			FAbyssUiInputRequest Request;
			Request.Kind = Action == EAbyssInputAction::StoryAdvance ? EAbyssUiRequest::StoryAdvance : EAbyssUiRequest::StorySkip;
			Request.Device = Device;
			InputSubsystem->RouteUiRequest(Request);
		}
		return;
	}

	// ---- gameplay and HUD panels: in game, never under a story beat (save-ui-input 1.5 freeze gates) ----
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	if (Snap == nullptr || Snap->cinematic)
	{
		return;
	}
	const int32 SkillSlot = AbyssInputSkillSlot(Action);
	if (SkillSlot != INDEX_NONE)
	{
		// Skill Tree hover/selection quick-bind: pressing 1..6 while the Skill Tree is open assigns to that slot instead of casting.
		if (!bFromInjection && SkillSlot >= 0 && SkillSlot < abyss::SkillBook::kHotbarSlots)
		{
			if (IAbyssUiRoot* UiRoot = AbyssGame != nullptr ? AbyssGame->GetUiRoot() : nullptr)
			{
				if (UiRoot->TryHandleSkillHotbarKey(SkillSlot))
				{
					return;
				}
			}
		}
		// Wave 2: keyboard 1/2/3 quick-pick while the Hades 3-Card Boon Draft modal is open.
		if (Snap->labyrinth.boonDraftOpen && !Snap->labyrinth.boonOffers.empty())
		{
			if (SkillSlot >= 0 && static_cast<size_t>(SkillSlot) < Snap->labyrinth.boonOffers.size())
			{
				SubmitCommand(abyss::CmdLabyrinthPickBoon{ SkillSlot });
			}
			return;
		}
		CastAbyssSkill(SkillSlot, Device, bFromInjection);
		return;
	}
	switch (Action)
	{
	case EAbyssInputAction::Dodge:
	{
		// C8 / combat 8.1: current WASD / stick direction if held; otherwise in desktop KBM mouse-primary play dodge toward
		// the mouse cursor when over the world (Diablo IV / PoE 2 feel), else zero = hero's facing.
		abyss::Vec2 DodgeDir = GetAbyssCoreScreenDir();
		const bool bDesktopKbm = !bFromInjection && Device == EAbyssInputDevice::KeyboardMouse && !bAbyssTouchLayout;
		if (DodgeDir.LengthSq() <= 1e-12 && bDesktopKbm && IsAbyssCursorOverWorld())
		{
			bool bHasPoint = false;
			abyss::Vec2 CursorPoint;
			const abyss::Vec2 TileAim = ComputeCursorAimDir(*Snap, bHasPoint, CursorPoint);
			if (bHasPoint && TileAim.LengthSq() > 1e-12)
			{
				// Exact inverse of abyss::ScreenDirToTile(s) = {s.x + s.y, -s.x + s.y}.
				DodgeDir = abyss::Vec2((TileAim.x - TileAim.y) * 0.5, (TileAim.x + TileAim.y) * 0.5);
			}
		}
		SubmitCommand(abyss::CmdDodge{DodgeDir});
		return;
	}
	case EAbyssInputAction::TargetCycle:
		SubmitCommand(abyss::CmdCycleTarget{});
		return;
	case EAbyssInputAction::ToggleAutoCombat:
		SubmitCommand(abyss::CmdToggleAutoCombat{});
		return;
	case EAbyssInputAction::CycleAutoLoot:
		SubmitCommand(abyss::CmdCycleAutoLoot{});
		return;
	case EAbyssInputAction::TownPortal:    // B (reclaimed from RMB / R): core refuses and logs when invalid
		SubmitCommand(abyss::CmdTownPortal{});
		return;
	case EAbyssInputAction::Interact:      // F: Execute staggered target in range, else Interact
		if (Snap->hero.executableTarget != abyss::kNoEntity)
		{
			SubmitCommand(abyss::CmdExecute{ Snap->hero.executableTarget });
		}
		else
		{
			SubmitCommand(abyss::CmdInteract{ abyss::kNoEntity });
		}
		return;
	case EAbyssInputAction::PotionHp:      // Q (Alt+Q orbits camera left instead of drinking)
		if (!bFromInjection && (IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt)))
		{
			return;
		}
		SubmitCommand(abyss::CmdUsePotion{ abyss::PotionSlot::Hp });
		return;
	case EAbyssInputAction::PotionMp:      // E (Alt+E orbits camera right instead of drinking)
		if (!bFromInjection && (IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt)))
		{
			return;
		}
		SubmitCommand(abyss::CmdUsePotion{ abyss::PotionSlot::Mp });
		return;
	case EAbyssInputAction::ActivateSpirit:   // R: Active Class Awakening Ultimate
		SubmitCommand(abyss::CmdActivateSpirit{});
		return;
	case EAbyssInputAction::SwapWeaponSet:    // X: Instant Dual Weapon-Set Swap (I <-> II)
		SubmitCommand(abyss::CmdSwapWeaponSet{});
		return;
	case EAbyssInputAction::OrbitReset:       // Home: smoothly ease orbit back to zone home angle
		if (AAbyssCameraRig* Rig = FindAbyssCameraRig())
		{
			Rig->ResetOrbitToHome();
		}
		return;
	case EAbyssInputAction::PanelInventory:
	case EAbyssInputAction::PanelCharacter:
	case EAbyssInputAction::PanelSkills:
	case EAbyssInputAction::PanelQuestLog:
	case EAbyssInputAction::PanelWorldMap:
	case EAbyssInputAction::PanelAchievements:
	case EAbyssInputAction::PanelSettings:
	case EAbyssInputAction::PanelPets:
		ToggleAbyssPanel(Action, Device);
		return;
	case EAbyssInputAction::PanelEmberTower:
		if (Snap->homesteadView.towerUnlocked || Snap->homesteadView.inTower)
		{
			if (InputSubsystem != nullptr)
			{
				FAbyssUiInputRequest TowerRequest;
				TowerRequest.Kind = EAbyssUiRequest::ToggleEmberTower;
				TowerRequest.Device = Device;
				InputSubsystem->RouteUiRequest(TowerRequest);
			}
		}
		return;
	case EAbyssInputAction::ToggleCombatLog:
		if (InputSubsystem != nullptr)
		{
			FAbyssUiInputRequest LogRequest;
			LogRequest.Kind = EAbyssUiRequest::ToggleCombatLog;
			LogRequest.Device = Device;
			InputSubsystem->RouteUiRequest(LogRequest);
		}
		return;
	default:
		return;
	}
}

void AAbyssPlayerController::CastAbyssSkill(int32 Slot, EAbyssInputDevice Device, bool bFromInjection)
{
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	if (Snap == nullptr)
	{
		return;
	}
	// DECISIONS C14 (classes-stats-skills 9.2): the core resolves the cast target once, at the press - the lock (a click
	// or touch tap on a monster already made it the lock: CmdAttackTarget), else the monster under the desktop cursor,
	// else the ringed / nearest monster within the cast reach - and selects its pick. The input layer only reports what
	// the device aims with; it never chooses the target itself.
	abyss::CmdCastSkill SkillCommand;
	SkillCommand.slot = Slot;
	SkillCommand.target = abyss::kNoEntity;   // would override the lock (rule a); the hovered monster is hoverTarget (b)
	const bool bFakingTouch = FSlateApplication::IsInitialized() && FSlateApplication::Get().IsFakingTouchEvents();
	const bool bDesktopPointer = Device == EAbyssInputDevice::KeyboardMouse && !bAbyssTouchLayout && !bFakingTouch;
	if (!bDesktopPointer)
	{
		// C8 teleport aim on touch / pad: the joystick / stick direction (screen space for the core's ScreenDirToTile).
		// Never on desktop: WASD / arrows only move the hero and the cursor aims, so a skill-bar click (no cursor point)
		// teleports to the lock, else ahead, not along the held move keys.
		SkillCommand.stickDir = GetAbyssCoreScreenDir();
	}
	// Desktop key press with the cursor on the world (not over the HUD or a panel): the living monster under the cursor
	// (rule b) and the ground tile under it (teleport destination; the no-target aim point / direction of C14 rule 3).
	// The monster is picked now and among monsters only: the hover state is a frame old and, like a click, prefers loot /
	// NPCs / props drawn over a monster. Never for HUD / touch presses: their "cursor" is the button itself.
	FVector2D MousePosition;
	if (!bFromInjection && bDesktopPointer && GetAbyssMouseViewportPosition(MousePosition) && IsAbyssCursorOverWorld())
	{
		const FAbyssPickResult HoveredMonster =
			AbyssPicking::PickMonster(*this, MousePosition, AbyssPcInput_MouseSlopSlate * GetUiDpiScale());
		if (HoveredMonster.IsValid())
		{
			SkillCommand.hoverTarget = HoveredMonster.Id;
		}
		abyss::Vec2 CursorTile;
		if (PickAbyssGroundTile(MousePosition, *Snap, CursorTile))
		{
			SkillCommand.hasPoint = true;
			SkillCommand.point = CursorTile;
		}
	}
	SubmitCommand(SkillCommand);
}

void AAbyssPlayerController::ToggleAbyssPanel(EAbyssInputAction Action, EAbyssInputDevice Device)
{
	abyss::PanelId Panel = abyss::PanelId::Inventory;
	if (!AbyssInputActionToPanel(Action, Panel))
	{
		return;
	}
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	if (Panel == abyss::PanelId::Pets && (Snap == nullptr || Snap->pets == nullptr || Snap->pets->Owned().empty()))
	{
		return;   // U6: the ley-beast panel exists once a beast is owned
	}
	if (UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem())
	{
		FAbyssUiInputRequest Request;
		Request.Kind = EAbyssUiRequest::TogglePanel;
		Request.Panel = Panel;
		Request.Device = Device;
		InputSubsystem->RouteUiRequest(Request);   // the UI owns open state and reports it (CmdOpenPanel / CmdClosePanel)
	}
}

// =====================================================================================================================
// Mouse
// =====================================================================================================================

void AAbyssPlayerController::HandleAbyssClickStarted()
{
	if (GetAbyssGameSnapshot() == nullptr)
	{
		return;
	}
	FVector2D MousePosition;
	if (!GetAbyssMouseViewportPosition(MousePosition))
	{
		return;
	}
	EndAbyssMouseHold();   // a hold whose release was missed
	FIntPoint HoldTile = AbyssPcInput_NoTile;
	bAbyssMouseHold = PressAbyssWorld(MousePosition, AbyssPcInput_MousePointerId, /*bTouchPress*/ false, HoldTile);
	AbyssMouseHoldTile = HoldTile;
}

void AAbyssPlayerController::HandleAbyssClickCompleted()
{
	bAbyssLmbAttackHold = false;
	EndAbyssMouseHold();
}

void AAbyssPlayerController::HandleAbyssAltClickStarted()
{
	if (!IsAbyssCursorOverWorld())
	{
		return;
	}
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	if (Snap == nullptr || Snap->cinematic || Snap->inputBlocked)
	{
		return;
	}
	const bool bShiftHeld = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
	// Diablo / PoE / Last Epoch paradigm: RMB casts the bound core skill aimed at cursor (hold to repeat).
	// Shift+RMB (or plain RMB when the RMB slot is intentionally empty) triggers Parry / Heavy / Shield Guard.
	if (!bShiftHeld && Snap->hero.rmbSkill.skillIndex >= 0)
	{
		bAbyssRmbSkillHold = true;
		AbyssRmbLastSkillCastSec = FPlatformTime::Seconds();
		CastAbyssSkill(abyss::SkillBook::kRmbSlot, EAbyssInputDevice::KeyboardMouse, /*bFromInjection*/ false);
		return;
	}
	BeginAbyssParryOrHeavy(EAbyssInputDevice::KeyboardMouse);
}

void AAbyssPlayerController::HandleAbyssAltClickCompleted()
{
	bAbyssRmbSkillHold = false;
	EndAbyssParryOrHeavy();
}

void AAbyssPlayerController::HandleAbyssParryHeavyStarted()
{
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	if (Snap == nullptr || Snap->cinematic || Snap->inputBlocked)
	{
		return;
	}
	BeginAbyssParryOrHeavy(EAbyssInputDevice::KeyboardMouse);
}

void AAbyssPlayerController::HandleAbyssParryHeavyCompleted()
{
	EndAbyssParryOrHeavy();
}

void AAbyssPlayerController::BeginAbyssParryOrHeavy(EAbyssInputDevice Device)
{
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	if (Snap == nullptr || Snap->cinematic)
	{
		return;
	}
	bAbyssRmbDown = true;
	bAbyssRmbFromTouch = Device == EAbyssInputDevice::Touch;
	bAbyssRmbHeavyStarted = false;
	AbyssRmbDownSec = FPlatformTime::Seconds();
	AbyssRmbLastRefreshSec = AbyssRmbDownSec;
}

void AAbyssPlayerController::EndAbyssParryOrHeavy()
{
	if (!bAbyssRmbDown)
	{
		return;
	}
	const bool bWasTouch = bAbyssRmbFromTouch;
	const bool bHeavyWasStarted = bAbyssRmbHeavyStarted;
	const double ElapsedMs = (FPlatformTime::Seconds() - AbyssRmbDownSec) * 1000.0;
	bAbyssRmbDown = false;
	bAbyssRmbSkillHold = false;
	bAbyssRmbFromTouch = false;
	bAbyssRmbHeavyStarted = false;

	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	if (Snap == nullptr || Snap->cinematic)
	{
		return;
	}
	bool bHasPoint = false;
	abyss::Vec2 CursorPoint;
	const abyss::Vec2 AimDir = bWasTouch ? Snap->hero.facing : ComputeCursorAimDir(*Snap, bHasPoint, CursorPoint);
	if (!bHeavyWasStarted && ElapsedMs < AbyssPcInput_RmbHoldThresholdMs)
	{
		SubmitCommand(abyss::CmdParry{ AimDir });
	}
	else
	{
		const double ChargeMs = FMath::Max(0.0, ElapsedMs - AbyssPcInput_RmbHoldThresholdMs);
		SubmitCommand(abyss::CmdHeavyAttack{ /*release*/ true, ChargeMs, AimDir });
	}
}

void AAbyssPlayerController::TickAbyssRmb(const abyss::Snapshot& Snap)
{
	if (bAbyssRmbSkillHold)
	{
		if (!IsInputKeyDown(EKeys::RightMouseButton) || !IsAbyssCursorOverWorld() || Snap.cinematic || Snap.inputBlocked ||
			Snap.hero.rmbSkill.skillIndex < 0)
		{
			bAbyssRmbSkillHold = false;
		}
		else
		{
			const double NowSec = FPlatformTime::Seconds();
			if ((NowSec - AbyssRmbLastSkillCastSec) >= AbyssPcInput_RmbSkillRepeatSec &&
				Snap.hero.rmbSkill.cooldownRemainingMs <= 0.0 && Snap.hero.rmbSkill.affordable)
			{
				AbyssRmbLastSkillCastSec = NowSec;
				CastAbyssSkill(abyss::SkillBook::kRmbSlot, EAbyssInputDevice::KeyboardMouse, /*bFromInjection*/ false);
			}
		}
	}
	if (!bAbyssRmbDown)
	{
		return;
	}
	const bool bParryKeyHeld = IsInputKeyDown(EKeys::RightMouseButton) || IsInputKeyDown(EKeys::G) ||
		IsInputKeyDown(EKeys::ThumbMouseButton);
	if (!bAbyssRmbFromTouch && !bParryKeyHeld)
	{
		EndAbyssParryOrHeavy();
		return;
	}
	const double NowSec = FPlatformTime::Seconds();
	const double ElapsedMs = (NowSec - AbyssRmbDownSec) * 1000.0;
	if (!bAbyssRmbHeavyStarted && ElapsedMs >= AbyssPcInput_RmbHoldThresholdMs)
	{
		bAbyssRmbHeavyStarted = true;
		AbyssRmbLastRefreshSec = NowSec;
		bool bHasPoint = false;
		abyss::Vec2 CursorPoint;
		const abyss::Vec2 AimDir = bAbyssRmbFromTouch ? Snap.hero.facing : ComputeCursorAimDir(Snap, bHasPoint, CursorPoint);
		SubmitCommand(abyss::CmdHeavyAttack{ /*release*/ false, 0.0, AimDir });
	}
	else if (bAbyssRmbHeavyStarted && (NowSec - AbyssRmbLastRefreshSec) >= AbyssPcInput_RmbRefreshIntervalSec)
	{
		AbyssRmbLastRefreshSec = NowSec;
		bool bHasPoint = false;
		abyss::Vec2 CursorPoint;
		const abyss::Vec2 AimDir = bAbyssRmbFromTouch ? Snap.hero.facing : ComputeCursorAimDir(Snap, bHasPoint, CursorPoint);
		SubmitCommand(abyss::CmdHeavyAttack{ /*release*/ false, 0.0, AimDir });
	}
}

void AAbyssPlayerController::TickAbyssOrbitAndAimLead(const abyss::Snapshot& Snap, float DeltaTime)
{
	AAbyssCameraRig* Rig = FindAbyssCameraRig();
	if (Rig == nullptr)
	{
		return;
	}
	const double RealDeltaSec = FMath::Min(FApp::GetDeltaTime(), 0.1);
	double OrbitDeltaDeg = 0.0;

	// 1. Middle-mouse drag orbit
	if (IsInputKeyDown(EKeys::MiddleMouseButton) && !Snap.inputBlocked)
	{
		FVector2D MousePosition;
		if (GetAbyssMouseViewportPosition(MousePosition))
		{
			if (bAbyssMmbDragging)
			{
				OrbitDeltaDeg += (MousePosition.X - AbyssMmbLastPos.X) * AbyssPcInput_OrbitDragDegPerPx;
			}
			AbyssMmbLastPos = MousePosition;
			bAbyssMmbDragging = true;
		}
	}
	else
	{
		bAbyssMmbDragging = false;
	}

	// 2. Alt+Q / Alt+E smooth orbit
	if (!Snap.inputBlocked && (IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt)))
	{
		if (IsInputKeyDown(EKeys::Q))
		{
			OrbitDeltaDeg -= AbyssPcInput_OrbitKeyDegPerSec * RealDeltaSec;
		}
		if (IsInputKeyDown(EKeys::E))
		{
			OrbitDeltaDeg += AbyssPcInput_OrbitKeyDegPerSec * RealDeltaSec;
		}
	}

	// 3. Gamepad Right-Stick X orbit
	const UEnhancedInputComponent* EnhancedComponent = Cast<UEnhancedInputComponent>(InputComponent);
	const UAbyssInputConfig* ActionConfig = AbyssInputConfig;
	if (!Snap.inputBlocked && EnhancedComponent != nullptr && ActionConfig != nullptr)
	{
		if (const UInputAction* OrbitStickAction = ActionConfig->GetAction(EAbyssInputAction::OrbitStick))
		{
			const float StickX = EnhancedComponent->GetBoundActionValue(OrbitStickAction).Get<float>();
			if (!FMath::IsNearlyZero(StickX))
			{
				OrbitDeltaDeg += static_cast<double>(StickX) * AbyssPcInput_OrbitStickDegPerSec * RealDeltaSec;
			}
		}
	}

	if (!FMath::IsNearlyZero(OrbitDeltaDeg))
	{
		Rig->AddOrbitInput(static_cast<float>(OrbitDeltaDeg));
	}

	// 4. Gentle viewport-space cursor aim-lead (desktop KBM over world):
	// Only active while holding a free-aim attack (LMB attack hold / Shift+LMB / RMB charged heavy) so hovering to click
	// monsters/loot never shifts the world under the cursor and walking with WASD never rubber-bands the camera.
	const UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem();
	const bool bDesktopKbm = !bAbyssTouchLayout && InputSubsystem != nullptr
		&& InputSubsystem->GetLastInputDevice() == EAbyssInputDevice::KeyboardMouse;
	const bool bActivelyAiming = bAbyssLmbAttackHold || bAbyssRmbDown || bAbyssRmbSkillHold;
	FVector2D MousePosition;
	int32 ViewW = 0;
	int32 ViewH = 0;
	GetViewportSize(ViewW, ViewH);
	if (bDesktopKbm && bActivelyAiming && !Snap.inputBlocked && ViewW > 1 && ViewH > 1
		&& GetAbyssMouseViewportPosition(MousePosition) && IsAbyssCursorOverWorld())
	{
		const double NdcX = FMath::Clamp((MousePosition.X / static_cast<double>(ViewW)) * 2.0 - 1.0, -1.0, 1.0);
		const double NdcY = FMath::Clamp(1.0 - (MousePosition.Y / static_cast<double>(ViewH)) * 2.0, -1.0, 1.0);
		const FVector2D Ndc(NdcX, NdcY);
		const double Radial = Ndc.Size();
		constexpr double Deadzone = 0.25;
		if (Radial > Deadzone)
		{
			const float Strength = static_cast<float>(FMath::Clamp((Radial - Deadzone) / (1.0 - Deadzone), 0.0, 1.0));
			const FVector2D GroundDir = Rig->ScreenToGroundDirection(Ndc / Radial);
			if (!GroundDir.IsNearlyZero())
			{
				Rig->SetAimLeadOffset(GroundDir, Strength);
				return;
			}
		}
	}
	Rig->SetAimLeadOffset(FVector2D::ZeroVector, 0.f);
}

abyss::Vec2 AAbyssPlayerController::ComputeCursorAimDir(const abyss::Snapshot& Snap, bool& OutHasPoint, abyss::Vec2& OutPoint) const
{
	OutHasPoint = false;
	OutPoint = Snap.hero.pos;
	FVector2D MousePosition;
	if (!bAbyssTouchLayout && GetAbyssMouseViewportPosition(MousePosition))
	{
		if (PickAbyssGroundTile(MousePosition, Snap, OutPoint))
		{
			OutHasPoint = true;
			const abyss::Vec2 Delta = OutPoint - Snap.hero.pos;
			if (Delta.LengthSq() > 1e-12)
			{
				return Delta.Normalized();
			}
		}
	}
	return Snap.hero.facing;
}

bool AAbyssPlayerController::IsClassicClickToMove() const
{
	const UAbyssGameInstance* AbyssGame = GetAbyssGameInstance();
	return AbyssGame != nullptr && AbyssGame->GetUserSettings().bClassicClickToMove;
}

void AAbyssPlayerController::EndAbyssMouseHold()
{
	if (bAbyssMouseHold)
	{
		bAbyssMouseHold = false;
		ReleaseAbyssHold(AbyssPcInput_MousePointerId);
	}
	AbyssMouseHoldTile = AbyssPcInput_NoTile;
}

// =====================================================================================================================
// Touch (world fingers; ue58-platform.md 8.3, world-map-nav.md 7.3)
// =====================================================================================================================

void AAbyssPlayerController::HandleAbyssTouchPressed(ETouchIndex::Type FingerIndex, FVector Location)
{
	if (UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem())
	{
		InputSubsystem->NotifyInputDevice(EAbyssInputDevice::Touch);
	}
	// A stale record of this finger (its release was missed) ends first.
	for (int32 TouchIndex = AbyssWorldTouches.Num() - 1; TouchIndex >= 0; --TouchIndex)
	{
		if (AbyssWorldTouches[TouchIndex].Finger == FingerIndex)
		{
			if (AbyssWorldTouches[TouchIndex].bHolding)
			{
				ReleaseAbyssHold(AbyssPcInput_TouchPointerId(FingerIndex));
			}
			AbyssWorldTouches.RemoveAt(TouchIndex);
		}
	}
	if (GetAbyssGameSnapshot() == nullptr)
	{
		return;
	}

	FAbyssWorldTouch NewTouch;
	NewTouch.Finger = FingerIndex;
	NewTouch.Position = FVector2D(Location.X, Location.Y);
	AbyssWorldTouches.Add(NewTouch);
	if (AbyssWorldTouches.Num() >= 2)
	{
		BeginAbyssPinch();   // two world fingers: camera zoom (W1), never a move
		return;
	}
	// One finger: the same press as a left click, hold-to-move from the first frame (world 7.3, no long-press delay).
	FIntPoint HoldTile = AbyssPcInput_NoTile;
	const bool bHolding = PressAbyssWorld(NewTouch.Position, AbyssPcInput_TouchPointerId(FingerIndex), /*bTouchPress*/ true, HoldTile);
	FAbyssWorldTouch& Stored = AbyssWorldTouches.Last();
	Stored.bHolding = bHolding;
	Stored.LastHoldTile = HoldTile;
}

void AAbyssPlayerController::HandleAbyssTouchMoved(ETouchIndex::Type FingerIndex, FVector Location)
{
	FAbyssWorldTouch* Moved = AbyssWorldTouches.FindByPredicate(
		[FingerIndex](const FAbyssWorldTouch& Candidate) { return Candidate.Finger == FingerIndex; });
	if (Moved == nullptr)
	{
		return;
	}
	Moved->Position = FVector2D(Location.X, Location.Y);
	if (!bAbyssPinching || AbyssWorldTouches.Num() < 2)
	{
		return;   // a holding finger's tile is streamed by TickAbyssHolds
	}
	const double NewDistance = FVector2D::Distance(AbyssWorldTouches[0].Position, AbyssWorldTouches[1].Position);
	if (AbyssPinchDistance > 1.0 && NewDistance > 1.0)
	{
		const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
		if (Snap != nullptr && !Snap->cinematic)
		{
			ApplyAbyssZoom(AbyssInputMath::PinchRatioToZoomSteps(static_cast<float>(NewDistance / AbyssPinchDistance)));
		}
	}
	AbyssPinchDistance = NewDistance;
}

void AAbyssPlayerController::HandleAbyssTouchReleased(ETouchIndex::Type FingerIndex, FVector Location)
{
	const int32 TouchIndex = AbyssWorldTouches.IndexOfByPredicate(
		[FingerIndex](const FAbyssWorldTouch& Candidate) { return Candidate.Finger == FingerIndex; });
	if (TouchIndex == INDEX_NONE)
	{
		return;
	}
	if (AbyssWorldTouches[TouchIndex].bHolding)
	{
		ReleaseAbyssHold(AbyssPcInput_TouchPointerId(FingerIndex));
	}
	AbyssWorldTouches.RemoveAt(TouchIndex);
	if (AbyssWorldTouches.Num() < 2)
	{
		bAbyssPinching = false;   // the remaining finger stays inert until it is lifted
		AbyssPinchDistance = 0.0;
	}
}

void AAbyssPlayerController::BeginAbyssPinch()
{
	bAbyssPinching = true;
	for (FAbyssWorldTouch& WorldTouch : AbyssWorldTouches)
	{
		if (WorldTouch.bHolding)
		{
			ReleaseAbyssHold(AbyssPcInput_TouchPointerId(WorldTouch.Finger));
			WorldTouch.bHolding = false;
		}
		WorldTouch.bInert = true;
	}
	AbyssPinchDistance = AbyssWorldTouches.Num() >= 2
		? FVector2D::Distance(AbyssWorldTouches[0].Position, AbyssWorldTouches[1].Position)
		: 0.0;
}

void AAbyssPlayerController::CancelAbyssWorldPointers()
{
	bAbyssLmbAttackHold = false;
	bAbyssRmbSkillHold = false;
	bAbyssMmbDragging = false;
	if (bAbyssRmbDown)
	{
		if (bAbyssRmbHeavyStarted)
		{
			SubmitCommand(abyss::CmdHeavyAttack{ /*release*/ true, 0.0, abyss::Vec2() });
		}
		bAbyssRmbDown = false;
	bAbyssRmbSkillHold = false;
		bAbyssRmbFromTouch = false;
		bAbyssRmbHeavyStarted = false;
	}
	EndAbyssMouseHold();
	for (const FAbyssWorldTouch& WorldTouch : AbyssWorldTouches)
	{
		if (WorldTouch.bHolding)
		{
			ReleaseAbyssHold(AbyssPcInput_TouchPointerId(WorldTouch.Finger));
		}
	}
	AbyssWorldTouches.Reset();
	bAbyssPinching = false;
	AbyssPinchDistance = 0.0;
}

// =====================================================================================================================
// World press / hold
// =====================================================================================================================

bool AAbyssPlayerController::PressAbyssWorld(const FVector2D& ScreenPosition, int32 PointerId, bool bTouchPress,
	FIntPoint& OutHoldTile)
{
	OutHoldTile = AbyssPcInput_NoTile;
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	if (Snap == nullptr)
	{
		return false;
	}
	if (Snap->cinematic)
	{
		// The story overlay normally takes its own taps; one that reaches the world advances the beat (StoryScene parity).
		if (UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem())
		{
			FAbyssUiInputRequest Request;
			Request.Kind = EAbyssUiRequest::StoryAdvance;
			Request.Device = bTouchPress ? EAbyssInputDevice::Touch : EAbyssInputDevice::KeyboardMouse;
			InputSubsystem->RouteUiRequest(Request);
		}
		return false;
	}
	if (AbyssLastReleasedPointer == PointerId)
	{
		AbyssLastReleasedPointer = INDEX_NONE;   // a new press supersedes the pending release re-send
	}

	// 1. An entity under the pointer (projected bounds, smart hover priority: NPC/Loot/Prop interact as before).
	// Default is Classic Mouse Click/Hold-to-Move (Diablo/PoE feel); holding Shift + LMB forces a stand-still free-aim
	// 3A attack toward the cursor even on empty ground or distant targets.
	const bool bForceStandAttack = !bTouchPress
		&& (IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift));
	const bool bClassic = bTouchPress || (IsClassicClickToMove() && !bForceStandAttack);
	const float SlopPixels = (bTouchPress ? AbyssPcInput_TouchSlopSlate : AbyssPcInput_MouseSlopSlate) * GetUiDpiScale();
	const FAbyssPickResult Pick = AbyssPicking::PickEntity(*this, ScreenPosition, SlopPixels);
	switch (Pick.Action)
	{
	case EAbyssPickAction::Attack:
		if (bClassic)
		{
			SubmitCommand(abyss::CmdAttackTarget{ Pick.Id });   // C7: classic approach to attack range
		}
		else
		{
			abyss::Vec2 AimDir = Pick.Tile - Snap->hero.pos;
			if (AimDir.LengthSq() > 1e-12)
			{
				AimDir = AimDir.Normalized();
			}
			SubmitCommand(abyss::CmdPrimaryAttack{ AimDir, /*hasPoint*/ true, Pick.Tile, Pick.Id });
			bAbyssLmbAttackHold = true;
			AbyssLmbLastAttackSec = FPlatformTime::Seconds();
		}
		return false;
	case EAbyssPickAction::Interact:
		if (!bForceStandAttack)
		{
			SubmitCommand(abyss::CmdInteract{ Pick.Id });       // W8 / Q6: walk there, act on arrival
			return false;
		}
		break;
	case EAbyssPickAction::PickUp:
		if (!bForceStandAttack)
		{
			SubmitCommand(abyss::CmdPickUp{ Pick.Id });         // I10 Q22: walk there, pick up on arrival
			return false;
		}
		break;
	case EAbyssPickAction::WalkTo:
		if (!bForceStandAttack)
		{
			// Proximity-only objects: a press at their tile (the core chain walks there and starts the hold).
			const abyss::Vec2 Tile = AbyssInputMath::ClampTileToZone(Pick.Tile, Snap->zone.cols, Snap->zone.rows);
			SubmitCommand(abyss::CmdPointerPress{ Tile, abyss::PointerButton::Primary, PointerId });
			OutHoldTile = AbyssPcInput_RoundedTile(Tile);
			return true;
		}
		break;
	case EAbyssPickAction::None:
		break;
	}

	// 2. Ground click: clicking near a Breach Fissure interacts; otherwise in Classic Mouse mode walk/hold-to-move,
	// or with Shift+LMB (or Free-Aim mode) fire a stand-still spatial CmdPrimaryAttack toward the cursor ground tile.
	abyss::Vec2 GroundTile;
	if (!PickAbyssGroundTile(ScreenPosition, *Snap, GroundTile))
	{
		return false;
	}
	// Wave 3: clicking directly on or near a dormant Breach Fissure walks there & opens it via CmdInteract.
	if (!bForceStandAttack)
	{
		const double BreachRadiusSq = 1.85 * 1.85;
		for (const abyss::WorldMarkerView& Marker : Snap->markers)
		{
			if (Marker.kind == abyss::MarkerKind::BreachFissure && Marker.armed && !Marker.sealed
				&& abyss::DistSq(Marker.pos, GroundTile) <= BreachRadiusSq)
			{
				SubmitCommand(abyss::CmdInteract{ Marker.id });
				return false;
			}
		}
	}
	if (!bClassic)
	{
		bool bClickedExit = false;
		if (!bForceStandAttack)
		{
			const double ExitRadiusSq = AbyssPcInput_ExitClickRadiusTiles * AbyssPcInput_ExitClickRadiusTiles;
			for (const abyss::WorldMarkerView& Marker : Snap->markers)
			{
				if (Marker.kind == abyss::MarkerKind::Exit || Marker.kind == abyss::MarkerKind::SubDungeonEntrance)
				{
					if (abyss::DistSq(Marker.pos, GroundTile) <= ExitRadiusSq)
					{
						bClickedExit = true;
						break;
					}
				}
			}
		}
		if (!bClickedExit)
		{
			abyss::Vec2 AimDir = GroundTile - Snap->hero.pos;
			if (AimDir.LengthSq() > 1e-12)
			{
				AimDir = AimDir.Normalized();
			}
			SubmitCommand(abyss::CmdPrimaryAttack{ AimDir, /*hasPoint*/ true, GroundTile, abyss::kNoEntity });
			bAbyssLmbAttackHold = true;
			AbyssLmbLastAttackSec = FPlatformTime::Seconds();
			return false;
		}
	}
	SubmitCommand(abyss::CmdPointerPress{ GroundTile, abyss::PointerButton::Primary, PointerId });
	OutHoldTile = AbyssPcInput_RoundedTile(GroundTile);
	return true;
}

void AAbyssPlayerController::UpdateAbyssHold(const FVector2D& ScreenPosition, int32 PointerId, FIntPoint& InOutLastTile)
{
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	abyss::Vec2 Tile;
	if (Snap == nullptr || !PickAbyssGroundTile(ScreenPosition, *Snap, Tile))
	{
		return;
	}
	InOutLastTile = AbyssPcInput_RoundedTile(Tile);
	// Stream continuous world tile coordinates every frame while held so the core can steer smoothly in 360 deg.
	SubmitCommand(abyss::CmdPointerHold{Tile, PointerId, true});
}

void AAbyssPlayerController::ReleaseAbyssHold(int32 PointerId)
{
	SubmitCommand(abyss::CmdPointerHold{abyss::Vec2(), PointerId, false});
	// A release swallowed by an input block (modal panel) would leave the core's hold active: re-send it on unblock.
	const abyss::Snapshot* Snap = GetAbyssGameSnapshot();
	AbyssLastReleasedPointer = (Snap != nullptr && Snap->inputBlocked) ? PointerId : INDEX_NONE;
}

// =====================================================================================================================
// Helpers
// =====================================================================================================================

const abyss::Snapshot* AAbyssPlayerController::GetAbyssGameSnapshot() const
{
	if (AbyssInputAppState != EAbyssAppState::InGame)
	{
		return nullptr;
	}
	const UAbyssGameInstance* AbyssGame = GetAbyssGameInstance();
	return AbyssGame != nullptr ? AbyssGame->GetSnapshot() : nullptr;
}

UEnhancedInputLocalPlayerSubsystem* AAbyssPlayerController::GetAbyssEnhancedInputSubsystem() const
{
	const ULocalPlayer* OwningLocalPlayer = GetLocalPlayer();
	return OwningLocalPlayer != nullptr ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(OwningLocalPlayer)
										: nullptr;
}

UAbyssInputSubsystem* AAbyssPlayerController::GetAbyssInputSubsystem() const
{
	return UAbyssInputSubsystem::Get(this);
}

double AAbyssPlayerController::GetAbyssCameraYaw() const
{
	if (const AAbyssCameraRig* ViewRig = Cast<AAbyssCameraRig>(GetViewTarget()))
	{
		return static_cast<double>(ViewRig->GetYawDegrees());
	}
	if (const AAbyssCameraRig* CachedRig = AbyssCameraRig.Get())
	{
		return static_cast<double>(CachedRig->GetYawDegrees());
	}
	if (PlayerCameraManager != nullptr)
	{
		return PlayerCameraManager->GetCameraRotation().Yaw;
	}
	return AbyssInputMath::DefaultCameraYawDegrees;
}

FVector2D AAbyssPlayerController::GetAbyssMoveInput() const
{
	if (AbyssInputAppState != EAbyssAppState::InGame)
	{
		return FVector2D::ZeroVector;
	}
	// Never keep running if the macOS / desktop window lost focus (Cmd-Tab / app deactivated).
	if (FSlateApplication::IsInitialized() && !FSlateApplication::Get().IsActive())
	{
		return FVector2D::ZeroVector;
	}
	// Poll live hardware WASD / arrow state directly so UI clicks, modal transitions, and Enhanced Input context
	// rebuilds never drop held movement keys or leave stale stuck input after release.
	const bool bUp = IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up);
	const bool bDown = IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down);
	const bool bLeft = IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left);
	const bool bRight = IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right);
	const FVector2D KbmMove(
		(bRight ? 1.0 : 0.0) - (bLeft ? 1.0 : 0.0),
		(bUp ? 1.0 : 0.0) - (bDown ? 1.0 : 0.0));
	if (!KbmMove.IsNearlyZero(1.0e-4))
	{
		return KbmMove;
	}
	// Fall back to Enhanced Input only when a gamepad left stick or virtual touch joystick is actively driving IA_Move.
	const UAbyssInputSubsystem* InputSubsystem = GetAbyssInputSubsystem();
	const bool bNonKbmMoveActive = InputSubsystem != nullptr
		&& (InputSubsystem->IsVirtualStickActive() || InputSubsystem->GetLastInputDevice() == EAbyssInputDevice::Gamepad);
	if (!bNonKbmMoveActive)
	{
		return FVector2D::ZeroVector;
	}
	const UEnhancedInputComponent* EnhancedComponent = Cast<UEnhancedInputComponent>(InputComponent);
	const UAbyssInputConfig* ActionConfig = AbyssInputConfig;
	const UInputAction* MoveAction = ActionConfig != nullptr ? ActionConfig->GetAction(EAbyssInputAction::Move) : nullptr;
	if (EnhancedComponent == nullptr || MoveAction == nullptr)
	{
		return FVector2D::ZeroVector;
	}
	return EnhancedComponent->GetBoundActionValue(MoveAction).Get<FVector2D>();
}

abyss::Vec2 AAbyssPlayerController::GetAbyssCoreScreenDir() const
{
	return AbyssInputMath::ScreenInputToCoreScreen(GetAbyssMoveInput(), GetAbyssCameraYaw());
}

bool AAbyssPlayerController::GetAbyssMouseViewportPosition(FVector2D& OutPosition) const
{
	float MouseX = 0.0f;
	float MouseY = 0.0f;
	if (!GetMousePosition(MouseX, MouseY))
	{
		return false;
	}
	OutPosition = FVector2D(MouseX, MouseY);
	return true;
}

bool AAbyssPlayerController::PickAbyssGroundTile(const FVector2D& ScreenPosition, const abyss::Snapshot& Snap,
	abyss::Vec2& OutTile) const
{
	abyss::Vec2 Tile;
	if (!DeprojectToTile(ScreenPosition, Tile))
	{
		return false;
	}
	OutTile = AbyssInputMath::ClampTileToZone(Tile, Snap.zone.cols, Snap.zone.rows);
	return true;
}

bool AAbyssPlayerController::IsAbyssCursorOverWorld() const
{
	if (!FSlateApplication::IsInitialized())
	{
		return true;
	}
	FSlateApplication& SlateApp = FSlateApplication::Get();
	const TSharedPtr<SViewport> GameViewportWidget = SlateApp.GetGameViewport();
	if (!GameViewportWidget.IsValid())
	{
		return true;
	}
	const FVector2D CursorPosition = FVector2D(SlateApp.GetCursorPos());
	const FWidgetPath WidgetsUnderCursor = SlateApp.LocateWindowUnderMouse(CursorPosition, SlateApp.GetInteractiveTopLevelWindows());
	if (!WidgetsUnderCursor.IsValid())
	{
		return false;   // outside every game window
	}
	// The deepest hit-testable widget: the viewport itself (HUD roots are SelfHitTestInvisible) or one of the engine's own
	// full-screen game-layer containers; anything else is UI on top of the world.
	const SWidget& Leaf = WidgetsUnderCursor.Widgets.Last().Widget.Get();
	if (&Leaf == static_cast<const SWidget*>(GameViewportWidget.Get()))
	{
		return true;
	}
	static const FName GameLayerManagerType(TEXT("SGameLayerManager"));
	static const FName DebugCanvasType(TEXT("SDebugCanvas"));
	const FName LeafType = Leaf.GetType();
	return LeafType == GameLayerManagerType || LeafType == DebugCanvasType;
}

AAbyssCameraRig* AAbyssPlayerController::FindAbyssCameraRig()
{
	if (AAbyssCameraRig* ViewRig = Cast<AAbyssCameraRig>(GetViewTarget()))
	{
		AbyssCameraRig = ViewRig;
		return ViewRig;
	}
	if (AAbyssCameraRig* Cached = AbyssCameraRig.Get())
	{
		return Cached;
	}
	if (UWorld* GameWorld = GetWorld())
	{
		TActorIterator<AAbyssCameraRig> It(GameWorld);
		if (It)
		{
			AbyssCameraRig = *It;
			return *It;
		}
	}
	return nullptr;
}

void AAbyssPlayerController::ApplyAbyssZoom(float Notches)
{
	if (FMath::IsNearlyZero(Notches))
	{
		return;
	}
	if (AAbyssCameraRig* Rig = FindAbyssCameraRig())
	{
		Rig->AddZoomInput(Notches);
		if (UAbyssGameInstance* GameInstance = GetAbyssGameInstance())
		{
			const float NewZoom = Rig->GetZoomFactor();
			if (FMath::Abs(GameInstance->GetUserSettings().CameraZoom - NewZoom) >= 0.04f)
			{
				FAbyssUserSettings Updated = GameInstance->GetUserSettings();
				Updated.CameraZoom = NewZoom;
				GameInstance->ApplyUserSettings(Updated);
			}
		}
	}
}
