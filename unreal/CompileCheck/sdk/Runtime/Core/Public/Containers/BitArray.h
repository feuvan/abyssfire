// Stub SDK. Real header: Engine/Source/Runtime/Core/Public/Containers/BitArray.h (UE 5.x source knowledge).
#pragma once

#include "CoreTypes.h"
#include "Containers/ContainerAllocationPolicies.h"

class FDefaultBitArrayAllocator;

template <typename Allocator = FDefaultBitArrayAllocator>
class TBitArray
{
public:
	struct FBitReference
	{
		operator bool() const UE_STUB_BODY
		FBitReference& operator=(bool NewValue) UE_STUB_BODY
	};
	struct FConstBitReference
	{
		operator bool() const UE_STUB_BODY
	};

	TBitArray() UE_STUB_BODY
	TBitArray(bool bValue, int32 InNumBits) UE_STUB_BODY
	void Init(bool bValue, int32 InNumBits) UE_STUB_BODY
	void Empty(int32 ExpectedNumBits = 0) UE_STUB_BODY
	void Reset() UE_STUB_BODY
	int32 Num() const UE_STUB_BODY
	bool IsEmpty() const UE_STUB_BODY
	bool IsValidIndex(int32 InIndex) const UE_STUB_BODY
	FBitReference operator[](int32 Index) UE_STUB_BODY
	FConstBitReference operator[](int32 Index) const UE_STUB_BODY
};
