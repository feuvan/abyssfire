#include "UI/Hud/SAbyssHudBottom.h"

#include "Framework/Application/SlateApplication.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCanvas.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include <string>

#include "abyss/data/DataStore.h"
#include "abyss/hero/Skills.h"
#include "abyss/items/Inventory.h"

#include "Framework/AbyssText.h"
#include "UI/AbyssUiStyle.h"
#include "UI/Core/AbyssUiDraw.h"
#include "UI/Panels/SAbyssSkillTreePanel.h"
#include "UI/Widgets/AbyssSkillDragDrop.h"
#include "UI/Widgets/AbyssUiWidgets.h"

namespace
{
	FVector2D AbyssHudBottom_Local(double X, double Y)
	{
		return FVector2D(X, Y - SAbyssHudBottom::RegionTop);
	}

	FLinearColor AbyssHudBottom_AutoLootColor(const FAbyssUiStyle& UiStyle, abyss::AutoLootMode Mode)
	{
		switch (Mode)
		{
		case abyss::AutoLootMode::Off: return FAbyssUiStyle::Rgb(0xb0a8b4);
		case abyss::AutoLootMode::All: return FAbyssUiStyle::Rgb(0xe0d8cc);
		case abyss::AutoLootMode::Magic: return UiStyle.QualityColor(abyss::ItemQuality::Magic);
		case abyss::AutoLootMode::Rare: return UiStyle.QualityColor(abyss::ItemQuality::Rare);
		case abyss::AutoLootMode::Legendary: return UiStyle.QualityColor(abyss::ItemQuality::Legendary);
		}
		return FAbyssUiStyle::Rgb(0xb0a8b4);
	}

	/**
	 * Interactive HUD skill slot (supports 0..5 and kRmbSlot=6):
	 * - Left-click: completes Skill Tree click-to-assign if active, else casts the slot's skill.
	 * - Left-drag: drags the bound skill to another slot (swap) or off the bar (clear).
	 * - Drop: accepts FAbyssSkillDragDropOp from Skill Tree or another HUD slot.
	 * - Right-click: opens the quick learned-skill picker popup right above the slot.
	 * - Hover: displays full skill tooltip (or empty-slot bind hint).
	 */
	class SAbyssHudSkillSlotHit : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAbyssHudSkillSlotHit) {}
			SLATE_ARGUMENT(int32, SlotIndex)
			SLATE_ARGUMENT(EAbyssInputAction, Action)
			SLATE_EVENT(FSimpleDelegate, OnOpenPicker)
			SLATE_EVENT(FOnAbyssIndexSelected, OnDragHoverChanged)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InCtx, const TSharedRef<FAbyssHudState>& InState)
		{
			Ctx = InCtx;
			State = InState;
			SlotIndex = InArgs._SlotIndex;
			Action = InArgs._Action;
			OnOpenPicker = InArgs._OnOpenPicker;
			OnDragHoverChanged = InArgs._OnDragHoverChanged;
			ChildSlot[SNullWidget::NullWidget];
		}

		virtual ~SAbyssHudSkillSlotHit() override
		{
			if (Ctx.IsValid())
			{
				Ctx->HideTooltip(this);
			}
		}

		const FAbyssHudSkillSlot& SlotInfo() const
		{
			return SlotIndex == abyss::SkillBook::kRmbSlot ? State->RmbSlot : State->Slots[SlotIndex];
		}

		virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			Ctx->HideTooltip(this);
			if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
			{
				OnOpenPicker.ExecuteIfBound();
				return FReply::Handled();
			}
			if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				if (Ctx->SelectedAssignSkill >= 0 && !Ctx->IsHeroDying())
				{
					Ctx->Submit(abyss::CmdSetHotbar{ SlotIndex, Ctx->SelectedAssignSkill });
					Ctx->ClearSelectedAssignSkill();
					Ctx->PlaySound(abyss::SfxId::Click);
					return FReply::Handled();
				}
				const FAbyssHudSkillSlot& Info = SlotInfo();
				if (Info.bBound && Info.SkillIndex >= 0 && !Ctx->IsHeroDying())
				{
					bPendingClickCast = true;
					return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
				}
				// Clicking an empty slot opens the quick-picker so players can bind a skill immediately!
				OnOpenPicker.ExecuteIfBound();
				return FReply::Handled();
			}
			return FReply::Handled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			if (bPendingClickCast && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				bPendingClickCast = false;
				if (MyGeometry.IsUnderLocation(MouseEvent.GetScreenSpacePosition()))
				{
					Ctx->PressAction(Action);
				}
			}
			return FReply::Handled();
		}

		virtual FReply OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			bPendingClickCast = false;
			const FAbyssHudSkillSlot& Info = SlotInfo();
			if (!Info.bBound || Info.SkillIndex < 0 || Ctx->IsHeroDying())
			{
				return FReply::Unhandled();
			}
			Ctx->HideTooltip(this);
			Ctx->ClosePopup();
			return FReply::Handled().BeginDragDrop(
				FAbyssSkillDragDropOp::New(Ctx.ToSharedRef(), Info.SkillIndex, SlotIndex, Info.SkillId, Info.Name));
		}

		virtual void OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override
		{
			if (DragDropEvent.GetOperationAs<FAbyssSkillDragDropOp>().IsValid())
			{
				OnDragHoverChanged.ExecuteIfBound(SlotIndex);
			}
		}

		virtual void OnDragLeave(const FDragDropEvent& DragDropEvent) override
		{
			if (DragDropEvent.GetOperationAs<FAbyssSkillDragDropOp>().IsValid())
			{
				OnDragHoverChanged.ExecuteIfBound(INDEX_NONE);
			}
		}

		virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override
		{
			return DragDropEvent.GetOperationAs<FAbyssSkillDragDropOp>().IsValid() ? FReply::Handled() : FReply::Unhandled();
		}

		virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override
		{
			OnDragHoverChanged.ExecuteIfBound(INDEX_NONE);
			if (const TSharedPtr<FAbyssSkillDragDropOp> Op = DragDropEvent.GetOperationAs<FAbyssSkillDragDropOp>())
			{
				Op->bDroppedOnSlot = true;
				if (!Ctx->IsHeroDying() && Op->SkillIndex >= 0)
				{
					Ctx->Submit(abyss::CmdSetHotbar{ SlotIndex, Op->SkillIndex });
					Ctx->ClearSelectedAssignSkill();
					Ctx->PlaySound(abyss::SfxId::Click);
				}
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

		virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			SCompoundWidget::OnMouseEnter(MyGeometry, MouseEvent);
			if (MouseEvent.IsTouchEvent() || Ctx->IsTouch() || Ctx->DraggingSkill >= 0)
			{
				return;
			}
			const FAbyssHudSkillSlot& Info = SlotInfo();
			const abyss::Snapshot* Snap = Ctx->GetSnapshot();
			if (Snap != nullptr && Info.bBound && Info.SkillIndex >= 0)
			{
				Ctx->ShowTooltip(SAbyssSkillTreePanel::MakeSkillTooltip(Ctx.ToSharedRef(), *Snap, Info.SkillIndex),
					FVector2D(MouseEvent.GetScreenSpacePosition()), this);
			}
			else
			{
				const TSharedRef<FAbyssUiContext> Context = Ctx.ToSharedRef();
				const FAbyssUiPalette& C = Context->Style().Colors();
				const FText Label = SlotIndex == abyss::SkillBook::kRmbSlot
					? Context->LocOr("ui.hud.rmbEmptyTip", TEXT("Right-Click Core Skill Slot\nRight-click to choose a skill, or drag from Skill Tree (K).\nEmpty slot falls back to Parry / Heavy Attack."))
					: Context->LocOr("ui.hud.slotEmptyTip", TEXT("Empty Skill Slot\nRight-click to choose a skill, or drag from Skill Tree (K)."));
				Ctx->ShowTooltip(
					SNew(SAbyssCardFrame, Context).Padding(FMargin(10.f, 8.f))
					[
						AbyssUi::Label(*Context, Label, 11.f, C.TextSoft, false, 1, 260.f)
					],
					FVector2D(MouseEvent.GetScreenSpacePosition()), this);
			}
		}

		virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override
		{
			SCompoundWidget::OnMouseLeave(MouseEvent);
			bPendingClickCast = false;
			Ctx->HideTooltip(this);
		}

	private:
		TSharedPtr<FAbyssUiContext> Ctx;
		TSharedPtr<FAbyssHudState> State;
		int32 SlotIndex = 0;
		EAbyssInputAction Action = EAbyssInputAction::Skill1;
		FSimpleDelegate OnOpenPicker;
		FOnAbyssIndexSelected OnDragHoverChanged;
		bool bPendingClickCast = false;
	};
}

void SAbyssHudBottom::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext, const TSharedRef<FAbyssHudState>& InState)
{
	Ctx = InContext;
	State = InState;
	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(1280.f)
		.HeightOverride(RegionHeight)
		[
			SAssignNew(HitCanvas, SCanvas)
			.Visibility(EVisibility::SelfHitTestInvisible)
		]
	];
	RebuildLayout();
}

SAbyssHudBottom::FLayout SAbyssHudBottom::MakeLayout(bool bTouch)
{
	FLayout L;
	L.bTouch = bTouch;
	if (!bTouch)
	{
		// Desktop ARPG layout: symmetric 554 px plate housing [RMB] | [1..6] | Utility, framed by HP/MP orbs.
		L.OrbR = 44.f;
		L.HpOrb = AbyssHudBottom_Local(335.0, 668.0);
		L.MpOrb = AbyssHudBottom_Local(945.0, 668.0);
		L.PlatePos = AbyssHudBottom_Local(363.0, 628.0);
		L.PlateSize = FVector2D(554.0, 96.0);
		L.SpiritPos = AbyssHudBottom_Local(421.0, 639.0);
		L.SpiritSize = FVector2D(312.0, 6.0);
		L.SpiritLabel = AbyssHudBottom_Local(381.0, 642.0);
		L.ExpPos = AbyssHudBottom_Local(381.0, 705.0);
		L.ExpSize = FVector2D(518.0, 8.0);
		L.SkillSize = 44.f;
		L.RmbPos = AbyssHudBottom_Local(381.0, 654.0);
		L.SkillStart = AbyssHudBottom_Local(439.0, 654.0);
		L.SkillGap = 6.f;
		L.UtilityStart = AbyssHudBottom_Local(743.0, 654.0);
		L.UtilitySize = FVector2D(50.0, 44.0);
		L.UtilityGap = 5.f;
		// I4 potion quick slots: medallions at the inner top of each orb (port addition).
		L.PotionCenters[0] = AbyssHudBottom_Local(296.0, 616.0);
		L.PotionCenters[1] = AbyssHudBottom_Local(984.0, 616.0);
		L.PotionR = 15.f;
		// 3A Action-RPG badges: Awakening [R] and Dual Weapon-Set [I | II] side-by-side right of MP orb (clear of Combat Log).
		L.AwakenPos = AbyssHudBottom_Local(996.0, 650.0);
		L.AwakenSize = FVector2D(82.0, 42.0);
		L.WeaponSwapPos = AbyssHudBottom_Local(1084.0, 650.0);
		L.WeaponSwapSize = FVector2D(62.0, 42.0);
		L.ComboCenter = AbyssHudBottom_Local(830.0, 642.0);
		L.PromptCenter = AbyssHudBottom_Local(640.0, 612.0);
		L.PortalCenter = AbyssHudBottom_Local(640.0, 586.0);
		L.FontScale = 1.f;
	}
	else
	{
		// save-ui-input 6.2 touch column (no skill row / utility: the touch layer has them).
		L.OrbR = 50.f;
		L.HpOrb = AbyssHudBottom_Local(350.0, 662.0);
		L.MpOrb = AbyssHudBottom_Local(768.0, 662.0);
		L.PlatePos = AbyssHudBottom_Local(350.0, 636.0);
		L.PlateSize = FVector2D(418.0, 88.0);
		L.SpiritPos = AbyssHudBottom_Local(456.0, 654.0);
		L.SpiritSize = FVector2D(192.0, 8.0);
		L.SpiritLabel = AbyssHudBottom_Local(412.0, 658.0);
		L.ExpPos = AbyssHudBottom_Local(412.0, 690.0);
		L.ExpSize = FVector2D(294.0, 12.0);
		L.SkillSize = 0.f;
		L.PromptCenter = AbyssHudBottom_Local(559.0, 616.0);
		L.PortalCenter = AbyssHudBottom_Local(559.0, 596.0);
		L.FontScale = 1.6f;
	}
	return L;
}

float SAbyssHudBottom::Px(float Desktop) const
{
	// save-ui-input 6.1 hfs(n): desktop n, touch max(round(1.6 n), 18).
	return Layout.bTouch ? FMath::Max(FMath::RoundToFloat(Desktop * 1.6f), 18.f) : Desktop;
}

TSharedRef<SWidget> SAbyssHudBottom::MakeHitArea(TFunction<void()> OnPress, TFunction<void()> OnRightPress, TSharedPtr<SWidget>& OutWidget)
{
	FSimpleDelegate Press;
	if (OnPress)
	{
		Press = FSimpleDelegate::CreateLambda(MoveTemp(OnPress));
	}
	FSimpleDelegate RightPress;
	if (OnRightPress)
	{
		RightPress = FSimpleDelegate::CreateLambda(MoveTemp(OnRightPress));
	}
	TSharedRef<SWidget> Area = SNew(SAbyssHitArea, Ctx.ToSharedRef())
		.OnPressed(Press)
		.OnRightPressed(RightPress)
		[
			SNullWidget::NullWidget
		];
	OutWidget = Area;
	return Area;
}

void SAbyssHudBottom::RebuildLayout()
{
	Layout = MakeLayout(Ctx->IsTouch());
	HitCanvas->ClearChildren();
	for (TSharedPtr<SWidget>& Widget : SkillButtons)
	{
		Widget.Reset();
	}
	RmbButton.Reset();
	for (TSharedPtr<SWidget>& Widget : UtilityButtons)
	{
		Widget.Reset();
	}
	for (TSharedPtr<SWidget>& Widget : PotionButtons)
	{
		Widget.Reset();
	}
	WeaponSwapButton.Reset();
	AwakenButton.Reset();
	for (TSharedPtr<SWidget>& Widget : BlockAreas)
	{
		Widget.Reset();
	}

	// Blockers over the plate and the orbs (clicks there never walk the hero, Q12).
	const auto AddBlock = [this](int32 Index, const FVector2D& Pos, const FVector2D& Size)
	{
		HitCanvas->AddSlot()
			.Position(Pos)
			.Size(Size)
			[
				MakeHitArea(nullptr, nullptr, BlockAreas[Index])
			];
	};
	AddBlock(0, Layout.PlatePos, FVector2D(Layout.PlateSize.X, RegionHeight - Layout.PlatePos.Y));
	AddBlock(1, Layout.HpOrb - FVector2D(Layout.OrbR, Layout.OrbR), FVector2D(Layout.OrbR * 2.f, Layout.OrbR * 2.f));
	AddBlock(2, Layout.MpOrb - FVector2D(Layout.OrbR, Layout.OrbR), FVector2D(Layout.OrbR * 2.f, Layout.OrbR * 2.f));

	if (Layout.bTouch)
	{
		return;
	}
	const TSharedRef<FAbyssUiContext> Context = Ctx.ToSharedRef();
	const TSharedRef<FAbyssHudState> HudState = State.ToSharedRef();
	const TWeakPtr<SAbyssHudBottom> WeakSelf = StaticCastSharedRef<SAbyssHudBottom>(AsShared());
	auto AddSkillSlotHit = [&](int32 Slot, const FVector2D& Pos, EAbyssInputAction Action, TSharedPtr<SWidget>& OutWidget)
	{
		TSharedRef<SAbyssHudSkillSlotHit> Hit = SNew(SAbyssHudSkillSlotHit, Context, HudState)
			.SlotIndex(Slot)
			.Action(Action)
			.OnOpenPicker_Lambda([WeakSelf, Slot]()
			{
				if (const TSharedPtr<SAbyssHudBottom> Self = WeakSelf.Pin())
				{
					Self->ShowSkillPickerPopup(Slot);
				}
			})
			.OnDragHoverChanged_Lambda([WeakSelf](int32 HoverSlot)
			{
				if (const TSharedPtr<SAbyssHudBottom> Self = WeakSelf.Pin())
				{
					Self->SetDragHoverSlot(HoverSlot);
				}
			});
		OutWidget = Hit;
		HitCanvas->AddSlot()
			.Position(Pos)
			.Size(FVector2D(Layout.SkillSize, Layout.SkillSize))
			[
				Hit
			];
	};
	AddSkillSlotHit(abyss::SkillBook::kRmbSlot, Layout.RmbPos, EAbyssInputAction::SkillRmb, RmbButton);
	for (int32 Slot = 0; Slot < 6; ++Slot)
	{
		const FVector2D Pos = Layout.SkillStart + FVector2D((Layout.SkillSize + Layout.SkillGap) * Slot, 0.0);
		const EAbyssInputAction Action = static_cast<EAbyssInputAction>(static_cast<int32>(EAbyssInputAction::Skill1) + Slot);
		AddSkillSlotHit(Slot, Pos, Action, SkillButtons[Slot]);
	}
	const EAbyssInputAction UtilityActions[2] = { EAbyssInputAction::ToggleAutoCombat, EAbyssInputAction::CycleAutoLoot };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FVector2D Pos = Layout.UtilityStart + FVector2D((Layout.UtilitySize.X + Layout.UtilityGap) * Index, 0.0);
		TFunction<void()> OnPress;
		if (Index < 2)
		{
			const EAbyssInputAction Action = UtilityActions[Index];
			OnPress = [Context, Action]() { Context->PressAction(Action); };
		}
		else
		{
			OnPress = [Context]()
			{
				if (IAbyssUiHost* Host = Context->GetHost())
				{
					Host->TogglePanel(abyss::PanelId::Inventory);
				}
			};
		}
		HitCanvas->AddSlot()
			.Position(Pos)
			.Size(Layout.UtilitySize)
			[
				MakeHitArea(MoveTemp(OnPress), nullptr, UtilityButtons[Index])
			];
	}
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const EAbyssInputAction Action = Slot == 0 ? EAbyssInputAction::PotionHp : EAbyssInputAction::PotionMp;
		const float R = Layout.PotionR + 2.f;
		HitCanvas->AddSlot()
			.Position(Layout.PotionCenters[Slot] - FVector2D(R, R))
			.Size(FVector2D(R * 2.f, R * 2.f))
			[
				MakeHitArea([Context, Action]() { Context->PressAction(Action); }, [this, Slot]() { ShowPotionPopup(Slot); }, PotionButtons[Slot])
			];
	}
	// 3A Action-RPG clickable Weapon-Set [I|II] swap badge & [R] Awakening Spirit button
	HitCanvas->AddSlot()
		.Position(Layout.WeaponSwapPos)
		.Size(Layout.WeaponSwapSize)
		[
			MakeHitArea([Context]() { Context->PressAction(EAbyssInputAction::SwapWeaponSet); }, nullptr, WeaponSwapButton)
		];
	HitCanvas->AddSlot()
		.Position(Layout.AwakenPos)
		.Size(Layout.AwakenSize)
		[
			MakeHitArea([Context]() { Context->PressAction(EAbyssInputAction::ActivateSpirit); }, nullptr, AwakenButton)
		];
}

void SAbyssHudBottom::ShowPotionPopup(int32 Slot)
{
	// I4: bind a quick slot to a potion base in the bag (or back to "best available").
	const abyss::Snapshot* Snap = Ctx->GetSnapshot();
	const abyss::DataStore* Data = Ctx->GetData();
	if (Snap == nullptr || Data == nullptr || Snap->inventory == nullptr)
	{
		return;
	}
	const abyss::ConsumableEffect Wanted = Slot == 0 ? abyss::ConsumableEffect::Heal : abyss::ConsumableEffect::Mana;
	TArray<std::string> Bases;
	for (const abyss::ItemInstance& Item : Snap->inventory->Bag())
	{
		const abyss::ItemBaseDef* Base = Data->FindItemBase(Item.baseId);
		if (Base != nullptr && Base->consumableEffect == Wanted && !Bases.Contains(Item.baseId))
		{
			Bases.Add(Item.baseId);
		}
	}
	const TSharedRef<FAbyssUiContext> Context = Ctx.ToSharedRef();
	const abyss::PotionSlot PotionSlot = Slot == 0 ? abyss::PotionSlot::Hp : abyss::PotionSlot::Mp;
	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	List->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
		[
			SNew(SAbyssButton, Context)
			.Text(Context->LocOr("ui.hud.potionBest", TEXT("Best available")))
			.Kind(EAbyssButtonKind::Ghost)
			.FontPx(12.f)
			.Width(160.f)
			.Height(26.f)
			.OnClicked_Lambda([Context, PotionSlot]()
			{
				Context->Submit(abyss::CmdSetPotionSlot{ PotionSlot, std::string() });
				Context->ClosePopup();
			})
		];
	for (const std::string& BaseId : Bases)
	{
		List->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
			[
				SNew(SAbyssButton, Context)
				.Text(FText::AsCultureInvariant(Context->ItemBaseName(BaseId)))
				.Icon(Context->ItemIcon(BaseId))
				.IconSize(18.f)
				.Kind(EAbyssButtonKind::Secondary)
				.FontPx(12.f)
				.Width(160.f)
				.Height(26.f)
				.OnClicked_Lambda([Context, PotionSlot, BaseId]()
				{
					Context->Submit(abyss::CmdSetPotionSlot{ PotionSlot, BaseId });
					Context->ClosePopup();
				})
			];
	}
	const TSharedPtr<SWidget> Anchor = PotionButtons[Slot];
	FVector2D Position = FVector2D(FSlateApplication::Get().GetCursorPos());
	if (Anchor.IsValid())
	{
		Position = FVector2D(Anchor->GetTickSpaceGeometry().GetAbsolutePosition());
	}
	Context->ShowPopup(SNew(SAbyssCardFrame, Context)[List], Position);
}

void SAbyssHudBottom::ShowSkillPickerPopup(int32 Slot)
{
	const abyss::Snapshot* Snap = Ctx->GetSnapshot();
	const abyss::DataStore* Data = Ctx->GetData();
	if (Snap == nullptr || Data == nullptr || Snap->skills == nullptr || Ctx->IsHeroDying())
	{
		return;
	}
	const abyss::SkillBook& Book = *Snap->skills;
	const TSharedRef<FAbyssUiContext> Context = Ctx.ToSharedRef();
	const FAbyssUiPalette& C = Context->Style().Colors();
	const bool bIsRmb = (Slot == abyss::SkillBook::kRmbSlot);
	const int32 CurrentBound = bIsRmb ? Book.RmbSkill() : Book.HotbarSkill(Slot);

	TSharedRef<SVerticalBox> Root = SNew(SVerticalBox);
	const FText Title = bIsRmb
		? Context->LocOr("ui.hud.pickRmbSkill", TEXT("Assign Right-Click Skill"))
		: Context->LocArgsOr("ui.hud.pickSlotSkill", TEXT("Assign Skill [{slot}]"), { FAbyssUiContext::Arg("slot", Slot + 1) });
	Root->AddSlot()
		.AutoHeight()
		.Padding(FMargin(4.f, 2.f, 4.f, 6.f))
		[
			AbyssUi::Label(*Context, Title, 12.f, C.GoldBright, true, 1)
		];

	// Collect all learned active skills and lay them out in a compact 2-column grid (Diablo / PoE2 quick picker).
	TArray<int32> Learned;
	for (size_t i = 0; i < Book.SkillCount(); ++i)
	{
		const int32 Idx = static_cast<int32>(i);
		if (!Book.Skill(Idx).passive && Book.Level(Idx) > 0)
		{
			Learned.Add(Idx);
		}
	}
	constexpr int32 Cols = 2;
	for (int32 RowStart = 0; RowStart < Learned.Num(); RowStart += Cols)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 Col = 0; Col < Cols && (RowStart + Col) < Learned.Num(); ++Col)
		{
			const int32 SkillIdx = Learned[RowStart + Col];
			const std::string SkillId = Book.Skill(SkillIdx).id;
			const FString Name = Context->SkillName(SkillId);
			const bool bSelected = (SkillIdx == CurrentBound);
			FString Badge;
			if (Book.RmbSkill() == SkillIdx)
			{
				Badge = TEXT("RMB");
			}
			else if (const int32 BoundNum = Book.HotbarSlotOf(SkillIdx); BoundNum >= 0)
			{
				Badge = FString::Printf(TEXT("%d"), BoundNum + 1);
			}
			const FString LabelText = Badge.IsEmpty() ? Name : FString::Printf(TEXT("%s [%s]"), *Name, *Badge);
			Row->AddSlot()
				.AutoWidth()
				.Padding(FMargin(2.f))
				[
					SNew(SAbyssHitArea, Context)
					.OnPressed_Lambda([Context, Slot, SkillIdx]()
					{
						Context->Submit(abyss::CmdSetHotbar{ Slot, SkillIdx });
						Context->ClearSelectedAssignSkill();
						Context->PlaySound(abyss::SfxId::Click);
						Context->ClosePopup();
					})
					[
						SNew(SBox)
						.WidthOverride(172.f)
						.HeightOverride(38.f)
						[
							SNew(SAbyssCanvas, Context, [Context, SkillId, Name, LabelText, bSelected](FAbyssPainter& P, const FVector2D& Size)
							{
								const FAbyssUiPalette& Palette = P.Style.Colors();
								const FLinearColor Bg = bSelected ? FAbyssUiStyle::Rgb(0x2a241b) : FAbyssUiStyle::Rgb(0x16141a);
								const FLinearColor Border = bSelected ? Palette.GoldBright : FAbyssUiStyle::Rgb(0x47414e);
								P.RoundBox(FVector2D::ZeroVector, Size, Bg, 4.f, Border, bSelected ? 1.8f : 1.f);
								AbyssUi::PaintSkillTile(P, *Context, SkillId, Name, FVector2D(4.0, 3.0), 32.f);
								P.Text(FVector2D(42.0, 11.0), LabelText, P.Style.Body(11.f, bSelected, 1),
									bSelected ? Palette.GoldBright : Palette.Text);
							})
						]
					]
				];
		}
		Root->AddSlot().AutoHeight()[Row];
	}

	if (CurrentBound >= 0)
	{
		Root->AddSlot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.f, 6.f, 0.f, 2.f))
			[
				SNew(SAbyssButton, Context)
				.Text(bIsRmb
					? Context->LocOr("ui.hud.clearRmbSlot", TEXT("Clear Slot (Use Parry/Heavy)"))
					: Context->LocOr("ui.skillTree.clear", TEXT("Clear")))
				.Kind(EAbyssButtonKind::Danger)
				.FontPx(11.f)
				.Width(bIsRmb ? 240.f : 150.f)
				.Height(26.f)
				.OnClicked_Lambda([Context, Slot]()
				{
					Context->Submit(abyss::CmdSetHotbar{ Slot, -1 });
					Context->PlaySound(abyss::SfxId::Click);
					Context->ClosePopup();
				})
			];
	}

	FVector2D Position = FVector2D(FSlateApplication::Get().GetCursorPos());
	const TSharedPtr<SWidget>& Anchor = bIsRmb ? RmbButton : SkillButtons[Slot];
	if (Anchor.IsValid())
	{
		Position = FVector2D(Anchor->GetTickSpaceGeometry().GetAbsolutePosition()) + FVector2D(0.0, -8.0);
	}
	Context->ShowPopup(SNew(SAbyssCardFrame, Context).Padding(FMargin(8.f))[Root], Position);
}

// =====================================================================================================================
// Paint
// =====================================================================================================================

int32 SAbyssHudBottom::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (!State->bValid)
	{
		return LayerId;
	}
	const double Now = Ctx->Now();
	FAbyssPainter P(AllottedGeometry, OutDrawElements, LayerId, InWidgetStyle, Ctx->Style());
	PaintPortal(P);
	PaintPrompt(P);
	PaintPlate(P);
	PaintSpirit(P, Now);
	PaintExp(P);
	if (!Layout.bTouch)
	{
		PaintSkillSlot(P, abyss::SkillBook::kRmbSlot, Now);
		// Subtle vertical gold divider between [RMB] core skill and [1]..[6] hotbar
		const double DivX = Layout.RmbPos.X + Layout.SkillSize + 7.0;
		P.Line(FVector2D(DivX, Layout.RmbPos.Y + 4.0), FVector2D(DivX, Layout.RmbPos.Y + Layout.SkillSize - 4.0),
			FAbyssUiStyle::WithAlpha(Ctx->Style().Colors().Gold, 0.45f), 1.5f);
		for (int32 Slot = 0; Slot < 6; ++Slot)
		{
			PaintSkillSlot(P, Slot, Now);
		}
		PaintUtility(P);
	}
	P.NextLayer();
	PaintOrb(P, Layout.HpOrb, Layout.OrbR, true, Now);
	PaintOrb(P, Layout.MpOrb, Layout.OrbR, false, Now);
	if (!Layout.bTouch)
	{
		PaintPotion(P, 0);
		PaintPotion(P, 1);
		PaintCombat3A(P, Now);
	}
	const int32 Layer = P.Layer;
	return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, Layer + 1, InWidgetStyle, bParentEnabled);
}

void SAbyssHudBottom::PaintPlate(FAbyssPainter& P) const
{
	// 8.5 HUD plate: iron-framed, #2c2730 -> #1a171d -> #0e0c10.
	const FVector2D Pos = Layout.PlatePos;
	const FVector2D Size(Layout.PlateSize.X, RegionHeight - Pos.Y + 6.0);
	P.RoundBox(Pos + FVector2D(0.0, -3.0), Size + FVector2D(0.0, 3.0), FLinearColor(0.f, 0.f, 0.f, 0.4f), 8.f);
	P.RoundBox(Pos, Size, FAbyssUiStyle::Rgb(0x1a171d), 7.f);
	P.VerticalGradient3(Pos + FVector2D(2.0, 6.0), Size - FVector2D(4.0, 6.0), FAbyssUiStyle::Rgb(0x2c2730), FAbyssUiStyle::Rgb(0x1a171d), 0.5f,
		FAbyssUiStyle::Rgb(0x0e0c10), 10);
	P.RoundBox(Pos, Size, FLinearColor::Transparent, 7.f, FAbyssUiStyle::Rgb(0x4a444f), 3.f);
	P.RoundBox(Pos + FVector2D(1.5, 1.5), Size - FVector2D(3.0, 3.0), FLinearColor::Transparent, 6.f,
		FAbyssUiStyle::WithAlpha(Ctx->Style().Colors().Gold, 0.5f), 1.f);
	P.Line(Pos + FVector2D(8.0, 1.5), Pos + FVector2D(Size.X - 8.0, 1.5), FLinearColor(1.f, 0.9f, 0.8f, 0.18f), 1.f);
}

void SAbyssHudBottom::PaintOrb(FAbyssPainter& P, const FVector2D& Center, float Radius, bool bHp, double Now) const
{
	const FAbyssHudState& S = *State;
	// M2 (2.A): Distinct class resource orb palette — Warrior Rage (fiery amber-crimson), Rogue Energy (gold-emerald), Mage Mana (sapphire).
	FLinearColor Liquid = FAbyssUiStyle::Rgb(0xc0281e);
	if (!bHp)
	{
		switch (S.Class)
		{
		case abyss::ClassId::Warrior: Liquid = FAbyssUiStyle::Rgb(0xd8581a); break;
		case abyss::ClassId::Rogue: Liquid = FAbyssUiStyle::Rgb(0xd4a818); break;
		case abyss::ClassId::Mage: default: Liquid = FAbyssUiStyle::Rgb(0x2a5fd6); break;
		}
	}
	const float Level = bHp ? S.HpLevel : S.MpLevel;
	const double Value = bHp ? S.Hp : S.Mana;
	const double Max = FMath::Max(1.0, bHp ? S.MaxHp : S.MaxMana);
	const FAbyssUiPalette& C = Ctx->Style().Colors();

	// dark back, liquid (masked to the circle), glass shine, ornate rim (6.3)
	P.Circle(Center + FVector2D(0.0, 3.0), Radius + 4.f, FLinearColor(0.f, 0.f, 0.f, 0.5f));
	P.Circle(Center, Radius, FAbyssUiStyle::Rgb(0x0a080c));
	FLinearColor LiquidColor = Liquid;
	const double Ratio = Value / Max;
	if (bHp && Ratio > 0.0 && Ratio < 0.3)
	{
		LiquidColor.A = static_cast<float>(0.6 + FMath::Sin(Now * 8.0) * 0.4);
	}
	const float Surface = FMath::Clamp(Level, 0.f, 1.f);
	const float Phase = S.WavePhase * (bHp ? 1.f : -0.8f);
	P.CircleLiquid(Center, Radius - 1.f, Surface, Phase, 2.2f, FAbyssUiStyle::Darken(LiquidColor, 0.25f));
	P.CircleLiquid(Center, Radius - 1.f, FMath::Max(0.f, Surface - 0.04f), Phase + 1.2f, 1.6f, LiquidColor);
	// glass shine and rim
	P.Circle(Center + FVector2D(-Radius * 0.3, -Radius * 0.38), Radius * 0.34f, FLinearColor(1.f, 1.f, 1.f, 0.08f));
	P.Circle(Center + FVector2D(-Radius * 0.36, -Radius * 0.46), Radius * 0.14f, FLinearColor(1.f, 1.f, 1.f, 0.16f));
	P.Ring(Center, Radius + 1.f, FAbyssUiStyle::Rgb(0x050407), 2.f);
	P.Ring(Center, Radius + 3.5f, FAbyssUiStyle::Rgb(0x4a444f), 3.f);
	P.Ring(Center, Radius + 5.f, FAbyssUiStyle::WithAlpha(C.Gold, 0.85f), 1.2f);
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const float A = UE_HALF_PI * Index - UE_HALF_PI;
		P.Diamond(Center + FVector2D(FMath::Cos(A), FMath::Sin(A)) * (Radius + 4.f), 6.f, C.Gold);
	}
	const FString Text = FString::Printf(TEXT("%s/%s"), *FAbyssUiContext::Int(static_cast<int64>(FMath::CeilToDouble(FMath::Max(0.0, Value)))),
		*FAbyssUiContext::Int(static_cast<int64>(FMath::RoundToDouble(Max))));
	P.TextCentered(Center, Text, Ctx->Style().Body(Layout.bTouch ? 21.f : 13.f, true, 3), FLinearColor::White);
	if (!bHp)
	{
		const char* ResKey = S.Class == abyss::ClassId::Warrior ? "ui.hud.resource.rage"
			: (S.Class == abyss::ClassId::Rogue ? "ui.hud.resource.energy" : "ui.hud.resource.mana");
		const TCHAR* ResFallback = S.Class == abyss::ClassId::Warrior ? TEXT("Rage")
			: (S.Class == abyss::ClassId::Rogue ? TEXT("Energy") : TEXT("Mana"));
		P.TextCentered(Center + FVector2D(0.0, Radius * 0.48), Ctx->LocOrStr(ResKey, ResFallback),
			Ctx->Style().Body(Layout.bTouch ? 12.f : 9.f, true, 2), FAbyssUiStyle::WithAlpha(FLinearColor::White, 0.85f));
	}
}

void SAbyssHudBottom::PaintSpirit(FAbyssPainter& P, double Now) const
{
	const FAbyssHudState& S = *State;
	const FAbyssUiStyle& UiStyle = Ctx->Style();
	const FSlateFontInfo LabelFont = UiStyle.Body(Px(10.f), true, 1);
	const FString Label = Ctx->LocOrStr("ui.hud.spirit", TEXT("Spirit"));
	const FVector2D LabelSize = FAbyssPainter::Measure(Label, LabelFont);
	P.Text(FVector2D(Layout.SpiritLabel.X, Layout.SpiritLabel.Y - LabelSize.Y * 0.5), Label, LabelFont, FAbyssUiStyle::Rgb(0xf0b060));
	const float Fraction = static_cast<float>(S.Spirit / FMath::Max(1.0, S.SpiritMax));
	FLinearColor Fill = S.SpiritColor;
	if (S.bResonating)
	{
		Fill.A = static_cast<float>(0.82 + FMath::Sin(Now * 12.0) * 0.18);
	}
	P.Bar(Layout.SpiritPos, Layout.SpiritSize, Fraction, Fill);
	const FSlateFontInfo ValueFont = UiStyle.Body(Px(10.f), false, 1);
	const FString Value = FString::Printf(TEXT("%s/%s"), *FAbyssUiContext::Int(static_cast<int64>(FMath::FloorToDouble(S.Spirit))),
		*FAbyssUiContext::Num(S.SpiritMax));
	const FVector2D ValueSize = FAbyssPainter::Measure(Value, ValueFont);
	P.Text(FVector2D(Layout.SpiritPos.X + Layout.SpiritSize.X + 6.0, Layout.SpiritPos.Y + Layout.SpiritSize.Y * 0.5 - ValueSize.Y * 0.5), Value,
		ValueFont, FAbyssUiStyle::Rgb(0xf0c080));
	FString ResonanceText;
	FSlateFontInfo ResonanceFont;
	FVector2D ResonanceCenter = FVector2D::ZeroVector;
	if (ResonanceLabel(ResonanceText, ResonanceFont, ResonanceCenter))
	{
		P.TextCentered(ResonanceCenter, ResonanceText, ResonanceFont, FAbyssUiStyle::Rgb(0xffd27a));
	}
	// M2 (2.A): Rogue 5-Pip Combo Points indicator directly above the Spirit bar!
	if (S.Class == abyss::ClassId::Rogue && S.MaxComboPoints > 0)
	{
		const int32 MaxPips = FMath::Clamp(S.MaxComboPoints, 1, 5);
		const double PipSpacing = 18.0;
		const double StartX = Layout.SpiritPos.X + Layout.SpiritSize.X * 0.5 - (MaxPips - 1) * PipSpacing * 0.5;
		const double PipY = Layout.SpiritPos.Y - 12.0;
		for (int32 i = 0; i < MaxPips; ++i)
		{
			const bool bLit = i < S.ComboPoints;
			const FVector2D PipCenter(StartX + i * PipSpacing, PipY);
			const FLinearColor FillCol = bLit
				? (S.ComboPoints >= MaxPips ? FAbyssUiStyle::Rgb(0xff522a) : FAbyssUiStyle::Rgb(0xffd84a))
				: FLinearColor(0.14f, 0.12f, 0.16f, 0.85f);
			P.Diamond(PipCenter, bLit ? 6.5f : 5.0f, FillCol);
		}
	}
}

bool SAbyssHudBottom::ResonanceLabel(FString& OutText, FSlateFontInfo& OutFont, FVector2D& OutCenter) const
{
	const FAbyssHudState& S = *State;
	if (!S.bResonating)
	{
		return false;
	}
	OutText = Ctx->LocArgsOrStr("ui.hud.resonance", TEXT("Resonance {seconds}s"),
		{ FAbyssUiContext::Arg("seconds", FAbyssUiContext::Fixed(S.ResonanceRemainingMs / 1000.0, 1)) });
	OutFont = Ctx->Style().Body(Px(11.f), true, 2);
	OutCenter = Layout.SpiritPos + FVector2D(Layout.SpiritSize.X * 0.5, -(Layout.bTouch ? 22.0 : 14.0));
	return true;
}

void SAbyssHudBottom::PaintExp(FAbyssPainter& P) const
{
	const FAbyssHudState& S = *State;
	const float Fraction = FMath::Clamp(static_cast<float>(static_cast<double>(S.Exp) / FMath::Max<double>(1.0, static_cast<double>(S.ExpToNext))), 0.f, 1.f);
	P.Bar(Layout.ExpPos, Layout.ExpSize, Fraction, FAbyssUiStyle::Rgb(0x9b4fd0), true);
	// 6.5: "Lv.{level}  ({exp}/{expToNext})" (no i18n key in the web either).
	const FString Text = FString::Printf(TEXT("Lv.%d  (%lld/%lld)"), S.Level, static_cast<long long>(S.Exp), static_cast<long long>(S.ExpToNext));
	P.TextCentered(Layout.ExpPos + Layout.ExpSize * 0.5, Text, Ctx->Style().Body(Px(10.f), true, 2), FAbyssUiStyle::Rgb(0xecd9ff));
}

void SAbyssHudBottom::PaintSkillSlot(FAbyssPainter& P, int32 Slot, double Now) const
{
	const FAbyssHudState& S = *State;
	const bool bIsRmb = (Slot == abyss::SkillBook::kRmbSlot);
	const FAbyssHudSkillSlot& Info = bIsRmb ? S.RmbSlot : S.Slots[Slot];
	const FAbyssUiStyle& UiStyle = Ctx->Style();
	const float Size = Layout.SkillSize;
	const FVector2D Pos = bIsRmb ? Layout.RmbPos : (Layout.SkillStart + FVector2D((Size + Layout.SkillGap) * Slot, 0.0));
	const FVector2D Center = Pos + FVector2D(Size * 0.5f, Size * 0.5f);
	const TSharedPtr<SWidget>& Btn = bIsRmb ? RmbButton : SkillButtons[Slot];
	const bool bHovered = Btn.IsValid() && Btn->IsHovered();
	const bool bAssigning = Ctx->IsAssigningSkill();
	const bool bDragTarget = (DragHoverSlot == Slot) && (Ctx->DraggingSkill >= 0);

	// Highlight live drop/assign targets when dragging or click-assigning from the Skill Tree!
	if (bDragTarget)
	{
		P.RoundBox(Pos - FVector2D(3.0, 3.0), FVector2D(Size + 6.f, Size + 6.f), FLinearColor(1.f, 0.85f, 0.35f, 0.16f),
			6.f, UiStyle.Colors().GoldBright, 2.5f);
	}
	else if (bAssigning)
	{
		const float Pulse = 0.55f + 0.35f * static_cast<float>(FMath::Sin(Now * 6.0));
		const FLinearColor TargetCol = bIsRmb ? UiStyle.Colors().GoldBright : FAbyssUiStyle::Rgb(0x6fd35a);
		P.RoundBox(Pos - FVector2D(2.0, 2.0), FVector2D(Size + 4.f, Size + 4.f), FLinearColor::Transparent,
			6.f, FAbyssUiStyle::WithAlpha(TargetCol, Pulse), 2.f);
	}
	else if (bHovered)
	{
		P.RoundBox(Pos - FVector2D(2.0, 2.0), FVector2D(Size + 4.f, Size + 4.f), FLinearColor::Transparent, 6.f, FLinearColor(1.f, 0.58f, 0.15f, 0.8f), 2.f);
	}
	const FLinearColor SlotBorder = bIsRmb ? FAbyssUiStyle::Rgb(0xd4a44a) : FAbyssUiStyle::Rgb(0x4a444f);
	P.RoundBox(Pos, FVector2D(Size, Size), FAbyssUiStyle::Rgb(0x0c0b0e), 4.f, SlotBorder, bIsRmb ? 2.f : 1.5f);
	const FString KeyLabel = [this, Slot, bIsRmb]()
	{
		if (bIsRmb)
		{
			return FString(TEXT("RMB"));
		}
		const FString Hint = Ctx->KeyHint(static_cast<EAbyssInputAction>(static_cast<int32>(EAbyssInputAction::Skill1) + Slot));
		return Hint.IsEmpty() ? FString::FromInt(Slot + 1) : Hint;
	}();
	if (!Info.bBound)
	{
		const FVector2D EmptyBadgePos = bIsRmb ? Center : (Center + FVector2D(13.0, 14.0));
		P.TextCentered(EmptyBadgePos, KeyLabel, UiStyle.Body(bIsRmb ? 10.f : 9.f, true, 1),
			bIsRmb ? FAbyssUiStyle::Rgb(0x8e7442) : FAbyssUiStyle::Rgb(0x4a4450));
		return;
	}
	const float IconSize = 36.f;
	const FVector2D IconPos = Center - FVector2D(IconSize * 0.5f, IconSize * 0.5f);
	FLinearColor IconTint = FLinearColor::White;
	if (!Info.bAffordable)
	{
		IconTint = FLinearColor(0.45f, 0.5f, 0.8f, 0.85f);   // not enough mana
	}
	const bool bCooling = Info.CooldownRemainingMs > 0.0 && Info.CooldownTotalMs > 0.0;
	// U11: the T_UI_SkillIcon_<id> tile in its Slate frame, the same tile as the skill tree's cards and hotbar row. Only a
	// missing texture falls back to the monogram tile (logged once): its letters sit up-left of centre (clear of the key
	// badge) while ready and shrink to a corner tag while cooling, so the centred seconds never print over them.
	FString Monogram;
	FLinearColor MonogramColor = FLinearColor::White;
	if (!AbyssUi::PaintSkillTile(P, *Ctx, Info.SkillId, Info.Name, IconPos, IconSize, IconTint, false))
	{
		const AbyssUi::FSkillBackdrop Backdrop = AbyssUi::SkillBackdrop(Ctx->GetData(), Info.SkillId);
		Monogram = AbyssUi::SkillMonogram(Info.Name);
		MonogramColor = FAbyssUiStyle::Lighten(Backdrop.Rim, 0.4f) * IconTint;
		if (!bCooling)
		{
			P.TextCentered(Center + FVector2D(-2.0, -3.0), Monogram, UiStyle.Body(Monogram.Len() == 1 ? 18.f : 14.f, true, 2), MonogramColor);
		}
	}
	// cooldown sweep (6.6): square-clipped pie from a0 = -90 + (1 - frac) * 360 clockwise to 270, black 0.66, gold hand.
	if (bCooling)
	{
		const float Frac = FMath::Clamp(static_cast<float>(Info.CooldownRemainingMs / Info.CooldownTotalMs), 0.f, 1.f);
		const float A0 = FMath::DegreesToRadians(-90.f + (1.f - Frac) * 360.f);
		const float A1 = FMath::DegreesToRadians(270.f);
		const float Half = Size * 0.5f - 3.f;
		P.SquarePie(Center, Half, A0, A1, FLinearColor(0.f, 0.f, 0.f, 0.66f));
		P.Line(Center, Center + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Half, FAbyssUiStyle::WithAlpha(UiStyle.Colors().GoldBright, 0.85f), 1.5f);
		const FString Seconds = FAbyssUiContext::Int(static_cast<int64>(FMath::CeilToDouble(Info.CooldownRemainingMs / 1000.0)));
		P.TextCentered(Center, Seconds, UiStyle.Body(15.f, true, 2), FLinearColor::White);
		if (!Monogram.IsEmpty())
		{
			P.TextCentered(Pos + FVector2D(10.0, 9.5), Monogram.Left(1), UiStyle.Body(10.f, true, 2), FAbyssUiStyle::WithAlpha(MonogramColor, 0.9f));
		}
	}
	// ready flash: 38x38 #fff0c0 (additive-looking) alpha 0.55 -> 0 over 320 ms
	const float FlashT = static_cast<float>((Now - Info.ReadyFlashTime) / 0.32);
	if (FlashT >= 0.f && FlashT < 1.f)
	{
		P.RoundBox(Center - FVector2D(19.0, 19.0), FVector2D(38.0, 38.0), FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xfff0c0), 0.55f * (1.f - FlashT)), 3.f);
	}
	// buffered glow (EvSkillBuffered)
	if (Now < Info.BufferedUntil)
	{
		P.RoundBox(Pos - FVector2D(1.0, 1.0), FVector2D(Size + 2.f, Size + 2.f), FLinearColor::Transparent, 5.f,
			FAbyssUiStyle::WithAlpha(UiStyle.Colors().GoldBright, 0.9f), 2.f);
	}
	// key badge: 26x13 for RMB, 14x13 for 1..6
	const float BadgeW = bIsRmb ? 26.f : 14.f;
	const FVector2D Badge = Center + FVector2D(bIsRmb ? 7.0 : 13.0, 14.0);
	P.RoundBox(Badge - FVector2D(BadgeW * 0.5f, 6.5f), FVector2D(BadgeW, 13.0), FAbyssUiStyle::Rgb(0x141216), 3.f,
		bIsRmb ? FAbyssUiStyle::Rgb(0xd4a44a) : FAbyssUiStyle::Rgb(0x6d6573), 1.f);
	P.TextCentered(Badge, KeyLabel, UiStyle.Body(bIsRmb ? 8.f : 9.f, true, 0),
		bIsRmb ? UiStyle.Colors().GoldBright : FAbyssUiStyle::Rgb(0xf0dcae));
}

void SAbyssHudBottom::PaintUtility(FAbyssPainter& P) const
{
	const FAbyssHudState& S = *State;
	const FAbyssUiStyle& UiStyle = Ctx->Style();
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FVector2D Pos = Layout.UtilityStart + FVector2D((Layout.UtilitySize.X + Layout.UtilityGap) * Index, 0.0);
		const FVector2D Size = Layout.UtilitySize;
		const bool bHovered = UtilityButtons[Index].IsValid() && UtilityButtons[Index]->IsHovered();
		const FAbyssButtonColors& Colors = UiStyle.ButtonColors(Index == 2 ? EAbyssButtonKind::Primary : EAbyssButtonKind::Secondary);
		FLinearColor Top = Colors.Top;
		FLinearColor Bottom = Colors.Bottom;
		FLinearColor Border = Colors.Border;
		if (bHovered)
		{
			Top = FAbyssUiStyle::Lighten(Top, 0.18f);
			Bottom = FAbyssUiStyle::Lighten(Bottom, 0.12f);
			Border = FAbyssUiStyle::Lighten(Border, 0.3f);
		}
		P.RoundBox(Pos + FVector2D(0.0, 2.0), Size, FLinearColor(0.f, 0.f, 0.f, 0.45f), 5.f);
		P.RoundBox(Pos, Size, FMath::Lerp(Top, Bottom, 0.5f), 5.f);
		P.VerticalGradient(Pos + FVector2D(1.0, 5.0), Size - FVector2D(2.0, 10.0), Top, Bottom, 5);
		P.RoundBox(Pos, Size, FLinearColor::Transparent, 5.f, Border, 1.2f);
		FString Label;
		FLinearColor LabelColor = Colors.Label;
		switch (Index)
		{
		case 0:
			Label = S.bAutoCombat ? Ctx->LocOrStr("ui.hud.autoCombat.on", TEXT("AUTO\nON")) : Ctx->LocOrStr("ui.hud.autoCombat.off", TEXT("AUTO\nOFF"));
			LabelColor = S.bAutoCombat ? FAbyssUiStyle::Rgb(0x8ff07a) : FAbyssUiStyle::Rgb(0xb0a8b4);
			break;
		case 1:
		{
			const std::string Mode(abyss::EnumName(S.AutoLoot));
			Label = Ctx->LocOrStr("ui.hud.autoLoot." + Mode, TEXT("LOOT"));
			LabelColor = AbyssHudBottom_AutoLootColor(UiStyle, S.AutoLoot);
			break;
		}
		default:
			Label = Ctx->LocOrStr("ui.hud.inventoryBtn", TEXT("Bag\n(I)"));
			LabelColor = bHovered ? Colors.LabelHover : Colors.Label;
			break;
		}
		// two-line labels: draw each line centred
		TArray<FString> Lines;
		Label.ParseIntoArray(Lines, TEXT("\n"), true);
		const FSlateFontInfo Font = UiStyle.Body(10.f, true, 1);
		const double LineH = 12.0;
		const double StartY = Pos.Y + Size.Y * 0.5 - LineH * (Lines.Num() - 1) * 0.5;
		for (int32 Line = 0; Line < Lines.Num(); ++Line)
		{
			P.TextCentered(FVector2D(Pos.X + Size.X * 0.5, StartY + LineH * Line), Lines[Line], Font, LabelColor);
		}
	}
}

void SAbyssHudBottom::PaintPotion(FAbyssPainter& P, int32 Slot) const
{
	const FAbyssHudState& S = *State;
	const abyss::PotionSlotView& View = S.Potions[Slot];
	const FVector2D Center = Layout.PotionCenters[Slot];
	const float R = Layout.PotionR;
	const bool bHovered = PotionButtons[Slot].IsValid() && PotionButtons[Slot]->IsHovered();
	const FLinearColor Medallion = Slot == 0 ? FAbyssUiStyle::Rgb(0x6a1c1c) : FAbyssUiStyle::Rgb(0x1c2c6a);
	const bool bEmpty = View.count <= 0 || View.baseId.empty();
	P.Circle(Center + FVector2D(0.0, 1.5), R + 2.f, FLinearColor(0.f, 0.f, 0.f, 0.5f));
	P.Circle(Center, R, bEmpty ? FAbyssUiStyle::Darken(Medallion, 0.5f) : Medallion, bHovered ? Ctx->Style().Colors().GoldBright : Ctx->Style().Colors().Gold,
		1.5f);
	if (!bEmpty)
	{
		if (const FSlateBrush* Icon = Ctx->ItemIcon(View.baseId))
		{
			P.Brush(Center - FVector2D(R * 0.8f, R * 0.8f), FVector2D(R * 1.6f, R * 1.6f), Icon);
		}
		else
		{
			P.Circle(Center + FVector2D(0.0, 2.0), R * 0.45f, Slot == 0 ? FAbyssUiStyle::Rgb(0xe0283c) : FAbyssUiStyle::Rgb(0x2f6cf0));
			P.Box(Center + FVector2D(-2.0, -R * 0.62), FVector2D(4.0, R * 0.4), FAbyssUiStyle::Rgb(0xbfb4a2));
		}
		const FString Count = FAbyssUiContext::Int(View.count);
		P.TextCentered(Center + FVector2D(R * 0.7, R * 0.72), Count, Ctx->Style().Body(10.f, true, 2), FLinearColor::White);
	}
	else
	{
		// Nothing of this kind in the bag: a ghost flask in the slot's colour, so the medallion reads as an empty HP / MP
		// potion slot (click drinks, right click picks the potion) rather than a broken orb.
		const FLinearColor Ghost = FAbyssUiStyle::WithAlpha(Slot == 0 ? FAbyssUiStyle::Rgb(0xe0283c) : FAbyssUiStyle::Rgb(0x2f6cf0), 0.4f);
		const FLinearColor Glass = FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xbfb4a2), 0.55f);
		const FVector2D Flask = Center + FVector2D(0.0, 2.0);
		P.Circle(Flask, R * 0.45f, Ghost);
		P.CircleOutline(Flask, R * 0.45f, Glass, 1.f, 24);
		P.Box(Center + FVector2D(-2.0, -R * 0.62), FVector2D(4.0, R * 0.4), Glass);
	}
	const FString Hint = Ctx->KeyHint(Slot == 0 ? EAbyssInputAction::PotionHp : EAbyssInputAction::PotionMp);
	if (!Hint.IsEmpty())
	{
		P.TextCentered(Center + FVector2D(-R * 0.75, -R * 0.75), Hint, Ctx->Style().Body(9.f, true, 2), FAbyssUiStyle::Rgb(0xf0dcae));
	}
}

void SAbyssHudBottom::PaintCombat3A(FAbyssPainter& P, double Now) const
{
	const FAbyssHudState& S = *State;
	const FAbyssUiStyle& UiStyle = Ctx->Style();
	const FAbyssUiPalette& C = UiStyle.Colors();

	// 1. Dual Weapon-Set [I | II] ([X]) swap badge
	{
		const FVector2D Pos = Layout.WeaponSwapPos;
		const FVector2D Size = Layout.WeaponSwapSize;
		const bool bHovered = WeaponSwapButton.IsValid() && WeaponSwapButton->IsHovered();
		const FLinearColor Border = bHovered ? C.GoldBright : (S.ActiveWeaponSet == 1 ? FAbyssUiStyle::Rgb(0x7ac4ff) : C.Gold);
		P.RoundBox(Pos + FVector2D(0.0, 2.0), Size, FLinearColor(0.f, 0.f, 0.f, 0.45f), 5.f);
		P.RoundBox(Pos, Size, FAbyssUiStyle::Rgb(0x16131a), 5.f, Border, bHovered ? 2.f : 1.4f);
		const FString SetI = TEXT("I");
		const FString SetII = TEXT("II");
		const FLinearColor ColorI = S.ActiveWeaponSet == 0 ? C.GoldBright : C.Dim;
		const FLinearColor ColorII = S.ActiveWeaponSet == 1 ? FAbyssUiStyle::Rgb(0x8be9fd) : C.Dim;
		P.TextCentered(Pos + FVector2D(Size.X * 0.30, Size.Y * 0.36), SetI, UiStyle.Title(13.f, true, 2), ColorI);
		P.TextCentered(Pos + FVector2D(Size.X * 0.50, Size.Y * 0.36), TEXT("|"), UiStyle.Body(11.f, false, 1), C.Muted);
		P.TextCentered(Pos + FVector2D(Size.X * 0.72, Size.Y * 0.36), SetII, UiStyle.Title(13.f, true, 2), ColorII);
		const FString KeyHint = Ctx->KeyHint(EAbyssInputAction::SwapWeaponSet);
		const FString Sub = FString::Printf(TEXT("[%s]"), KeyHint.IsEmpty() ? TEXT("X") : *KeyHint);
		P.TextCentered(Pos + FVector2D(Size.X * 0.50, Size.Y * 0.76), Sub, UiStyle.Body(9.f, true, 1), FAbyssUiStyle::Rgb(0xd0c4a8));
	}

	// 2. 3-pip Combo chain + Riposte ready glow + Heavy Charge / Shield Guard gauge
	{
		const FVector2D Center = Layout.ComboCenter;
		for (int32 Pip = 0; Pip < 3; ++Pip)
		{
			const bool bLit = Pip < S.ComboStep;
			const FVector2D PipPos = Center + FVector2D((Pip - 1) * 14.0, 0.0);
			P.Diamond(PipPos, 8.f, bLit ? (Pip == 2 ? FAbyssUiStyle::Rgb(0xff6b2b) : C.GoldBright) : FAbyssUiStyle::Rgb(0x2e2a34));
		}
		if (S.bRiposteReady)
		{
			const float Pulse = static_cast<float>(0.55 + 0.45 * FMath::Sin(Now * 11.0));
			P.RoundBox(Layout.PlatePos - FVector2D(2.0, 2.0), Layout.PlateSize + FVector2D(4.0, 4.0),
				FLinearColor::Transparent, 8.f, FAbyssUiStyle::WithAlpha(C.GoldBright, 0.55f * Pulse), 2.5f);
			const FString RiposteText = Ctx->LocOrStr("ui.combat3a.riposte", TEXT("Riposte Ready"));
			P.TextCentered(FVector2D(Layout.PlatePos.X + Layout.PlateSize.X * 0.5, Layout.PlatePos.Y - 10.0),
				RiposteText, UiStyle.Body(11.f, true, 2), FAbyssUiStyle::WithAlpha(C.GoldBright, 0.8f + 0.2f * Pulse));
		}
		if (S.bHeavyCharging || S.bShieldGuarding)
		{
			const FVector2D BarSize(124.0, 6.0);
			const FVector2D BarPos(Layout.PlatePos.X + Layout.PlateSize.X * 0.5 - BarSize.X * 0.5, Layout.PlatePos.Y - 22.0);
			const float Frac = S.bShieldGuarding ? 1.f : FMath::Clamp(static_cast<float>(S.HeavyChargeRatio), 0.f, 1.f);
			const FLinearColor Fill = S.bShieldGuarding ? FAbyssUiStyle::Rgb(0x55aaff)
				: FMath::Lerp(FAbyssUiStyle::Rgb(0xffb830), FAbyssUiStyle::Rgb(0xff4a18), Frac);
			P.Bar(BarPos, BarSize, Frac, Fill);
		}
	}

	// 3. Blazing clickable [R] Awakening Spirit badge/orb
	{
		const FVector2D Pos = Layout.AwakenPos;
		const FVector2D Size = Layout.AwakenSize;
		const bool bReady = S.Spirit >= FMath::Max(1.0, S.SpiritMax) - 0.5;
		const bool bActive = S.bAwakened;
		const bool bHovered = AwakenButton.IsValid() && AwakenButton->IsHovered();
		const float Pulse = static_cast<float>(0.5 + 0.5 * FMath::Sin(Now * 8.0));
		const FLinearColor AuraColor = S.Class == abyss::ClassId::Mage ? FAbyssUiStyle::Rgb(0x5eb8ff)
			: (S.Class == abyss::ClassId::Rogue ? FAbyssUiStyle::Rgb(0xc068ff) : FAbyssUiStyle::Rgb(0xff7a28));
		if (bReady || bActive)
		{
			P.RoundBox(Pos - FVector2D(3.0, 3.0), Size + FVector2D(6.0, 6.0),
				FAbyssUiStyle::WithAlpha(AuraColor, 0.16f + 0.16f * Pulse), 7.f,
				FAbyssUiStyle::WithAlpha(AuraColor, 0.70f + 0.30f * Pulse), 2.f);
		}
		const FLinearColor Fill = (bReady || bActive) ? FAbyssUiStyle::Darken(AuraColor, 0.65f) : FAbyssUiStyle::Rgb(0x16131a);
		const FLinearColor Border = (bReady || bActive) ? (bHovered ? FLinearColor::White : AuraColor) : FAbyssUiStyle::Rgb(0x4a444f);
		P.RoundBox(Pos, Size, Fill, 5.f, Border, (bReady || bActive) ? 1.8f : 1.2f);
		const FString KeyHint = Ctx->KeyHint(EAbyssInputAction::ActivateSpirit);
		const FString KeyTag = FString::Printf(TEXT("[%s]"), KeyHint.IsEmpty() ? TEXT("R") : *KeyHint);
		FString TopLabel;
		if (bActive)
		{
			TopLabel = FString::Printf(TEXT("%s %.1fs"), *KeyTag, FMath::Max(0.0, S.AwakenedRemainingMs / 1000.0));
		}
		else
		{
			const char* AwakenKey = S.Class == abyss::ClassId::Mage ? "ui.combat3a.awaken.mage"
				: (S.Class == abyss::ClassId::Rogue ? "ui.combat3a.awaken.rogue" : "ui.combat3a.awaken.warrior");
			const FString Title = Ctx->LocOrStr(AwakenKey, TEXT("AWAKEN"));
			TopLabel = bReady ? FString::Printf(TEXT("%s %s"), *KeyTag, *Title.Left(4)) : FString::Printf(TEXT("%s %d%%"), *KeyTag,
				FMath::RoundToInt(FMath::Clamp(S.Spirit / FMath::Max(1.0, S.SpiritMax), 0.0, 1.0) * 100.0));
		}
		P.TextCentered(Pos + Size * 0.5, TopLabel, UiStyle.Body(10.f, true, 2),
			(bReady || bActive) ? FAbyssUiStyle::Rgb(0xfff0c8) : C.Muted);
	}
}

void SAbyssHudBottom::PaintPrompt(FAbyssPainter& P) const
{
	const FAbyssHudState& S = *State;
	if (Layout.bTouch || S.PromptKind == abyss::InteractKind::None || S.bDying)
	{
		return;
	}
	// world 7.4: "<key> Talk / Pick up / Open" over the skill bar (touch shows its own Talk / Use button).
	FString Label;
	switch (S.PromptKind)
	{
	case abyss::InteractKind::Npc: Label = Ctx->LocOrStr("sys.mobile.interact.talk", TEXT("Talk")); break;
	case abyss::InteractKind::Loot: Label = Ctx->LocOrStr("sys.mobile.interact.pickup", TEXT("Pick up")); break;
	case abyss::InteractKind::HiddenReward:
	case abyss::InteractKind::EventPuzzle: Label = Ctx->LocOrStr("sys.mobile.interact.open", TEXT("Open")); break;
	// U6 (3D note 13): the pit mouth - "Enter The Pit of the Faithful" (SAbyssHud builds the label when the prompt
	// appears: AbyssSubDungeonRules::EnterPrompt).
	case abyss::InteractKind::SubDungeon:
		Label = S.PromptName.IsEmpty() ? Ctx->LocOrStr("ui.abyss.enter", TEXT("Enter")) : S.PromptName;
		break;
	case abyss::InteractKind::BreachFissure:
		Label = Ctx->LocOrStr("breach.prompt.interact", TEXT("Open Breach Fissure"));
		break;
	case abyss::InteractKind::WorldShrine:
		Label = Ctx->LocOrStr("ui.interact.shrine", TEXT("Activate Shrine"));
		break;
	default: Label = Ctx->LocOrStr("sys.mobile.interact.use", TEXT("Use")); break;
	}
	const FString Key = Ctx->KeyHint(EAbyssInputAction::Interact);
	const FSlateFontInfo Font = Ctx->Style().Body(12.f, true, 2);
	const FVector2D LabelSize = FAbyssPainter::Measure(Label, Font);
	const double KeyW = Key.IsEmpty() ? 0.0 : FMath::Max(20.0, FAbyssPainter::Measure(Key, Font).X + 10.0);
	const double TotalW = LabelSize.X + KeyW + (KeyW > 0.0 ? 6.0 : 0.0) + 20.0;
	FVector2D Pos = Layout.PromptCenter - FVector2D(TotalW * 0.5, 13.0);
	// The resonance timer (6.4; the web has no prompt) is centred 14 px over the spirit bar (y 625 = the prompt's bottom
	// edge), so its upper half shares the prompt's bottom rows right by the box's lower-left corner (second playtest,
	// 9.webp: the text ends ~5 px left of the box). While both show and the timer comes within 12 px of the box in x,
	// the prompt lifts to sit 1 px over the timer's measured line box (~9 px at 11 px; never into the portal bar).
	FString ResonanceText;
	FSlateFontInfo ResonanceFont;
	FVector2D ResonanceCenter = FVector2D::ZeroVector;
	if (ResonanceLabel(ResonanceText, ResonanceFont, ResonanceCenter))
	{
		const FVector2D ResonanceHalf = FAbyssPainter::Measure(ResonanceText, ResonanceFont) * 0.5;
		const double ResonanceTop = ResonanceCenter.Y - ResonanceHalf.Y;
		const bool bNearX = ResonanceCenter.X - ResonanceHalf.X < Pos.X + TotalW + 12.0 && ResonanceCenter.X + ResonanceHalf.X + 12.0 > Pos.X;
		const bool bOverlapsY = ResonanceTop < Pos.Y + 27.0 && ResonanceCenter.Y + ResonanceHalf.Y > Pos.Y;
		if (bNearX && bOverlapsY)
		{
			Pos.Y = ResonanceTop - 1.0 - 26.0;
			if (S.bPortaling)
			{
				Pos.Y = FMath::Max(Pos.Y, Layout.PortalCenter.Y + 10.0);
			}
		}
	}
	P.RoundBox(Pos, FVector2D(TotalW, 26.0), FLinearColor(0.04f, 0.035f, 0.05f, 0.85f), 6.f, FAbyssUiStyle::WithAlpha(Ctx->Style().Colors().Gold, 0.8f), 1.f);
	double X = Pos.X + 10.0;
	if (KeyW > 0.0)
	{
		P.RoundBox(FVector2D(X, Pos.Y + 4.0), FVector2D(KeyW, 18.0), FAbyssUiStyle::Rgb(0x2c2730), 3.f, FAbyssUiStyle::Rgb(0x8a7a64), 1.f);
		P.TextCentered(FVector2D(X + KeyW * 0.5, Pos.Y + 13.0), Key, Font, Ctx->Style().Colors().GoldBright);
		X += KeyW + 6.0;
	}
	P.Text(FVector2D(X, Pos.Y + 13.0 - LabelSize.Y * 0.5), Label, Font, Ctx->Style().Colors().Parchment);
}

void SAbyssHudBottom::PaintPortal(FAbyssPainter& P) const
{
	const FAbyssHudState& S = *State;
	if (!S.bPortaling)
	{
		return;
	}
	// W3: the 1.5 s channel as a bar in the portal colour.
	const FVector2D Size(220.0, 8.0);
	const FVector2D Pos = Layout.PortalCenter - FVector2D(Size.X * 0.5, 0.0);
	const FString Text = Ctx->LocOrStr("zone.teleport.opening", TEXT("Opening a portal..."));
	P.TextCentered(Pos + FVector2D(Size.X * 0.5, -10.0), Text, Ctx->Style().Body(Px(12.f), true, 2), FAbyssUiStyle::Rgb(0x9fc4ff));
	P.Bar(Pos, Size, static_cast<float>(S.PortalProgress), FAbyssUiStyle::Rgb(0x4488ff));
}
