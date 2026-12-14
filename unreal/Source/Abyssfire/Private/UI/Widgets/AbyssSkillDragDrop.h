// FAbyssSkillDragDropOp: Slate Drag-and-Drop operation for binding/rearranging skills between SAbyssSkillTreePanel
// and the live desktop SAbyssHudBottom hotbar ([RMB] and [1]..[6]).
#pragma once

#include "CoreMinimal.h"
#include "Input/DragAndDrop.h"
#include "Widgets/Layout/SBox.h"

#include <string>

#include "abyss/sim/Commands.h"

#include "UI/Core/AbyssUiContext.h"
#include "UI/Core/AbyssUiDraw.h"
#include "UI/Widgets/AbyssUiWidgets.h"

class FAbyssSkillDragDropOp : public FDragDropOperation
{
public:
	DRAG_DROP_OPERATOR_TYPE(FAbyssSkillDragDropOp, FDragDropOperation)

	int32 SkillIndex = -1;
	int32 SourceSlot = INDEX_NONE;   // INDEX_NONE = dragged from Skill Tree; 0..5 or 6 (kRmbSlot) = dragged from HUD
	std::string SkillId;
	FString SkillName;
	TWeakPtr<FAbyssUiContext> Ctx;
	bool bDroppedOnSlot = false;

	static TSharedRef<FAbyssSkillDragDropOp> New(const TSharedRef<FAbyssUiContext>& InCtx, int32 InSkillIndex,
		int32 InSourceSlot, std::string InSkillId, FString InSkillName)
	{
		TSharedRef<FAbyssSkillDragDropOp> Op = MakeShared<FAbyssSkillDragDropOp>();
		Op->Ctx = InCtx;
		Op->SkillIndex = InSkillIndex;
		Op->SourceSlot = InSourceSlot;
		Op->SkillId = MoveTemp(InSkillId);
		Op->SkillName = MoveTemp(InSkillName);
		InCtx->BeginSkillDrag(InSkillIndex, InSourceSlot);
		Op->Construct();
		return Op;
	}

	virtual ~FAbyssSkillDragDropOp() override
	{
		if (const TSharedPtr<FAbyssUiContext> Context = Ctx.Pin())
		{
			Context->ClearSkillDrag();
			// Dragging a bound skill off the HUD hotbar onto empty space clears its slot (Diablo / WoW standard).
			if (!bDroppedOnSlot && SourceSlot != INDEX_NONE && !Context->IsHeroDying())
			{
				Context->Submit(abyss::CmdSetHotbar{ SourceSlot, -1 });
				Context->PlaySound(abyss::SfxId::Click);
			}
		}
	}

	virtual TSharedPtr<SWidget> GetDefaultDecorator() const override
	{
		const TSharedPtr<FAbyssUiContext> Context = Ctx.Pin();
		if (!Context.IsValid())
		{
			return nullptr;
		}
		const std::string Id = SkillId;
		const FString Name = SkillName;
		return SNew(SBox)
			.WidthOverride(48.f)
			.HeightOverride(48.f)
			[
				SNew(SAbyssCanvas, Context.ToSharedRef(), [Context, Id, Name](FAbyssPainter& P, const FVector2D& Size)
				{
					const FAbyssUiPalette& C = P.Style.Colors();
					P.RoundBox(FVector2D::ZeroVector, Size, FLinearColor(0.05f, 0.04f, 0.06f, 0.88f), 6.f, C.GoldBright, 2.f);
					AbyssUi::PaintSkillTile(P, *Context, Id, Name, FVector2D(4.0, 4.0), 40.f, FLinearColor(1.f, 1.f, 1.f, 0.94f));
				})
			];
	}
};
