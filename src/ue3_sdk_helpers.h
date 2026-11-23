// borderlands - safe readers for the UE3 object/name/FFrame layouts used by
// Borderlands 2.
//
// Layout sources:
//   - McSimp/Borderlands2SDK (1.0.35.4705 x86 SDK) & mellw0101/BL2_Classes (1.0.228)
//   - https://github.com/DemonRem/UnrealEngine3 (2011 branch, Core/FFrame/reflection)
//   src/GameSDK/Core_classes.h  (UObject/UField/UStruct/UFunction)
//   src/GameSDK/GameDefines.h   (FOutputDevice/FFrame/FName/TArray/FNameEntry)
// The guest is 32-bit big-endian; pointers and ints stay 4 bytes, so the SDK's
// 4-byte-packed offsets carry over. Every field read goes through the
// range-checked helpers in hook_utils.h; no guest pointer is dereferenced
// directly and no caller buffer is modified.
//
// Verified offsets (do not "correct" these to the smaller generic-UE3 layout):
//   FFrame.Node   = +0x10 (not +0x0C). BL2's FOutputDevice is 0x10 bytes:
//                   vtable + bAllowSuppression + bSuppressEventTag +
//                   bAutoEmitLineTerminator. load_fail_probe.cpp reads
//                   Node at fframe+0x10 and Code at fframe+0x18, and the
//                   2026-11-15 f1bad dump recorded +10=00978070,
//                   +14=43747FC0, +18=416E95FC, +1C=7018C1C0, +20=7018C7D0.
//   UObject.Name  = +0x2C (FName.Index +0x2C, Number +0x30), Class = +0x34.
//                   BL2 UObject carries HashNext (+0x04) and HashOuterNext
//                   (+0x10), so the older generic layout (+0x04 object
//                   integer / +0x1C Outer / +0x20 Name / +0x28 Class) does
//                   not apply. The 2026-11-15 20:35 object dump matches this
//                   header: +20=00026BDC, +24=FFFFFFFF, +28=405A5000,
//                   +2C=000024ED, +30=3, +34=408FC480, +38=40734EC0.
//                   See docs/ANDROID_BORDERLANDS2_COMPLETION_PLAN.md.
//
// UFunction trailing fields follow the 1.0.228.55487 class layout
// (mellw0101/BL2_Classes Core UFunction): OperPrecedence is a uint8 at +0x9C,
// NumParms a uint8 at +0x9D, ParmsSize uint16 at +0x9E, ReturnValueOffset
// uint16 at +0xA0, FirstStructWithDefaults at +0xA4 and Func at +0xA8.
// Reading +0x9C as a uint16 merged OperPrecedence into NumParms, and reading
// +0xA0 as a uint32 pulled the +0xA2 padding dword into ReturnValueOffset.
//
// These helpers allocate only when a caller asks for a description string;
// they are diagnostics, not hot-path code. Call sites should still gate them
// behind a bl_* CVAR and a CappedLog so a corrupt frame cannot flood the log.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "hook_utils.h"

namespace borderlands::ue3 {

// ---------------------------------------------------------------------------
// UObject ("Class Core.Object", 0x003C)
// ---------------------------------------------------------------------------
inline constexpr uint32_t kUObjectVfTable = 0x00;
inline constexpr uint32_t kUObjectHashNext = 0x04;
inline constexpr uint32_t kUObjectObjectFlags = 0x08;  // FQWord, 8 bytes
inline constexpr uint32_t kUObjectHashOuterNext = 0x10;
inline constexpr uint32_t kUObjectStateFrame = 0x14;
inline constexpr uint32_t kUObjectLinker = 0x18;
inline constexpr uint32_t kUObjectLinkerIndex = 0x1C;
// UObject::InternalIndex - this object's slot in the GObjObjects TArray.
// An index, never a pointer; the object owner uses it for lookups/dumps.
inline constexpr uint32_t kUObjectInternalIndex = 0x20;
// Legacy spelling kept so existing call sites keep compiling.
inline constexpr uint32_t kUObjectObjectInternalInteger = kUObjectInternalIndex;
inline constexpr uint32_t kUObjectNetIndex = 0x24;
inline constexpr uint32_t kUObjectOuter = 0x28;
inline constexpr uint32_t kUObjectName = 0x2C;  // FName, 8 bytes
inline constexpr uint32_t kUObjectClass = 0x34;
inline constexpr uint32_t kUObjectObjectArchetype = 0x38;
inline constexpr uint32_t kUObjectSize = 0x3C;

// ---------------------------------------------------------------------------
// UField / UStruct / UFunction ("Class Core.Field/Struct/Function")
// ---------------------------------------------------------------------------
inline constexpr uint32_t kUFieldNext = 0x3C;
inline constexpr uint32_t kUFieldSize = 0x40;

inline constexpr uint32_t kUStructSuperStruct = 0x48;  // UStruct*
// Legacy spelling kept so existing call sites keep compiling.
inline constexpr uint32_t kUStructSuperField = kUStructSuperStruct;
inline constexpr uint32_t kUStructChildren = 0x4C;      // UField* (properties + functions)
inline constexpr uint32_t kUStructPropertySize = 0x50;  // uint16
inline constexpr uint32_t kUStructPropertyLink = 0x6C;  // UProperty* chain head
inline constexpr uint32_t kUStructSize = 0x8C;

// UProperty ("Class Core.Property", 0x0080). UField occupies +0x00..+0x3F;
// the SDK then places ArrayDim +0x40, ElementSize +0x44, PropertyFlags +0x48
// (QWORD), RepOffset +0x50, RepIndex +0x52, Category +0x54 (FName editor
// category - the property name is still UObject::Name at +0x2C), Offset +0x60
// and PropertyLinkNext +0x64.
inline constexpr uint32_t kUPropertyArrayDim = 0x40;      // int32
inline constexpr uint32_t kUPropertyElementSize = 0x44;  // int32
inline constexpr uint32_t kUPropertyCategory = 0x54;     // FName, 8 bytes
inline constexpr uint32_t kUPropertyOffset = 0x60;       // int32
inline constexpr uint32_t kUPropertyPropertyLinkNext = 0x64;  // UProperty*
inline constexpr uint32_t kUPropertySize = 0x80;

inline constexpr uint32_t kUFunctionFunctionFlags = 0x8C;
inline constexpr uint32_t kUFunctionINative = 0x90;  // uint16
inline constexpr uint32_t kUFunctionRepOffset = 0x92;  // uint16
inline constexpr uint32_t kUFunctionFriendlyName = 0x94;  // FName, 8 bytes
inline constexpr uint32_t kUFunctionOperPrecedence = 0x9C;  // uint8
inline constexpr uint32_t kUFunctionNumParms = 0x9D;  // uint8, NOT uint16
inline constexpr uint32_t kUFunctionParmsSize = 0x9E;  // uint16
inline constexpr uint32_t kUFunctionReturnValueOffset = 0xA0;  // uint16
inline constexpr uint32_t kUFunctionFirstStructWithDefaults = 0xA4;  // UStructProperty*
inline constexpr uint32_t kUFunctionFunc = 0xA8;  // native thunk
inline constexpr uint32_t kUFunctionSize = 0xB0;

// Bounds for WalkClassProperties(). A corrupt SuperStruct or PropertyLinkNext
// must cost at most these many range-checked reads, so a diagnostic walk can
// never turn into an unbounded chain walk on guest memory.
//
// 512 rather than a token 64: AWillowPlayerController declares ~640 properties
// (MyWillowPawn is #182, GFxUIManager is #430 in declaration order), so a
// tighter cap would always truncate before the fields bl_reflect_probe is asked
// to report. 512 still covers that class in either PropertyLink order, and the
// super-chain bound keeps the worst case at 8 * 512 reads.
inline constexpr uint32_t kMaxClassSuperLevels = 8;
inline constexpr uint32_t kMaxClassProperties = 512;

// ---------------------------------------------------------------------------
// FName / TArray / FNameEntry ("GameDefines.h")
// ---------------------------------------------------------------------------
inline constexpr uint32_t kFNameIndex = 0x00;
inline constexpr uint32_t kFNameNumber = 0x04;
inline constexpr uint32_t kFNameSize = 0x08;

inline constexpr uint32_t kTArrayData = 0x00;
inline constexpr uint32_t kTArrayCount = 0x04;
inline constexpr uint32_t kTArrayMax = 0x08;
inline constexpr uint32_t kTArraySize = 0x0C;

// X360 BL2 FNameEntry is 8 bytes of header + the ANSI name. Proven from
// artifacts/gaps/default_image.pe:
//   FName::StaticInit 0x823B0270 allocates FNameEntry("None") with
//   `li r3, 13` (0x823B0328 = 8-byte header + 4 chars + NUL), zeroes
//   entry+0 and entry+4 (0x823B0338/0x823B033C), then copies "None"
//   (0x820D62B0, from `lis 0x820D` @0x823B0334 + `addi 0x62B0` @0x823B0340)
//   with `addi r9, r9, 8` @0x823B0350, i.e. name at entry+0x08.
//   The GNames reader 0x823B00F0 loads Data[index] (0x823B0118/0x823B011C)
//   and calls strlen on `entry + 8` (`addi r3, r11, 8` @0x823B0130).
// Header layout: +0x00 = (GNames index << 1) | bWide, +0x04 = HashNext.
// The PC 1.0.35.4705 SDK's wider header does not apply to this build.
inline constexpr uint32_t kFNameEntryHeaderSize = 0x08;
inline constexpr uint32_t kFNameEntryName = 0x08;  // char Name[1024]
inline constexpr uint32_t kFNameEntryNameSize = 1024;
// Sanity bound for GNames.Count. BL2's table is far smaller; this only stops a
// corrupt Count from turning an index into an unbounded walk.
inline constexpr uint32_t kMaxGNamesCount = 4u * 1024u * 1024u;

// ---------------------------------------------------------------------------
// FOutputDevice + FFrame ("GameDefines.h", 0x0028)
// ---------------------------------------------------------------------------
inline constexpr uint32_t kFFrameNode = 0x10;  // UFunction* (UStruct* in the SDK)
inline constexpr uint32_t kFFrameObject = 0x14;
inline constexpr uint32_t kFFrameCode = 0x18;
inline constexpr uint32_t kFFrameLocals = 0x1C;
inline constexpr uint32_t kFFramePreviousFrame = 0x20;
inline constexpr uint32_t kFFrameOutParms = 0x24;
inline constexpr uint32_t kFFrameSize = 0x28;

// ---------------------------------------------------------------------------
// Range-checked scalar readers (big-endian guest order)
// ---------------------------------------------------------------------------

// Returns false instead of colliding with ReadGuestU32's 0xFFFFFFFF sentinel.
inline bool TryReadGuestU32(uint32_t address, uint32_t& out) {
  if (!borderlands::hooks::IsReadableGuestRange(address, sizeof(uint32_t))) {
    return false;
  }
  out = borderlands::hooks::ReadGuestU32(address);
  return true;
}

// Single-byte guest read (endianness-free). Returns 0xFFFFFFFF on an invalid
// range, matching hook_utils::ReadGuestU8, so a valid 0..255 byte can never
// collide with the sentinel.
inline uint32_t ReadGuestU8(uint32_t address) {
  auto* byte = borderlands::hooks::GuestPtr<uint8_t>(address, 1);
  return byte ? static_cast<uint32_t>(*byte) : 0xFFFFFFFFu;
}

// Big-endian guest uint16 read. Returns 0xFFFF on an invalid range.
inline uint32_t ReadGuestU16(uint32_t address) {
  auto* bytes = borderlands::hooks::GuestPtr<uint8_t>(address, sizeof(uint16_t));
  if (!bytes) {
    return 0xFFFFu;
  }
  return (static_cast<uint32_t>(bytes[0]) << 8) | static_cast<uint32_t>(bytes[1]);
}

inline std::string Hex32(uint32_t value) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  char text[9] = {};
  for (int i = 7; i >= 0; --i) {
    text[i] = kHex[value & 0xFu];
    value >>= 4;
  }
  return std::string(text, 8);
}

// ---------------------------------------------------------------------------
// Name resolution
// ---------------------------------------------------------------------------

struct FNameView {
  uint32_t index = 0;
  uint32_t number = 0;
  bool valid = false;
};

inline FNameView ReadFName(uint32_t guest_address) {
  FNameView name;
  if (!borderlands::hooks::IsReadableGuestRange(guest_address, kFNameSize)) {
    return name;
  }
  name.index = borderlands::hooks::ReadGuestU32(guest_address + kFNameIndex);
  name.number = borderlands::hooks::ReadGuestU32(guest_address + kFNameNumber);
  name.valid = true;
  return name;
}

// Resolve FName.Index through GNames, a TArray<FNameEntry*> at the caller's
// supplied guest VA (the global address is build/layout-specific). On success
// out holds the raw FNameEntry string; the "_<Number-1>" disambiguation
// suffix is applied by the formatting helpers, matching FName::AppendString.
inline bool ResolveFNameString(const FNameView& name, uint32_t gnames_tarray_va,
                               std::string& out) {
  out.clear();
  if (!name.valid || gnames_tarray_va == 0) {
    return false;
  }
  if (!borderlands::hooks::IsReadableGuestRange(gnames_tarray_va, kTArraySize)) {
    return false;
  }
  const uint32_t data = borderlands::hooks::ReadGuestU32(gnames_tarray_va + kTArrayData);
  const uint32_t count = borderlands::hooks::ReadGuestU32(gnames_tarray_va + kTArrayCount);
  if (data < borderlands::hooks::kMinGuestAddress || count == 0xFFFFFFFFu ||
      count > kMaxGNamesCount) {
    return false;
  }
  if (name.index >= count) {
    return false;
  }
  const uint64_t entry_slot =
      static_cast<uint64_t>(data) + static_cast<uint64_t>(name.index) * sizeof(uint32_t);
  if (entry_slot + sizeof(uint32_t) > 0x1'0000'0000ull) {
    return false;
  }
  uint32_t entry = 0;
  if (!TryReadGuestU32(static_cast<uint32_t>(entry_slot), entry) ||
      entry < borderlands::hooks::kMinGuestAddress) {
    return false;
  }
  const uint64_t name_address = static_cast<uint64_t>(entry) + kFNameEntryName;
  if (name_address > 0xFFFF'FFFFull) {
    return false;
  }
  const uint32_t name_va = static_cast<uint32_t>(name_address);
  const uint32_t first = borderlands::hooks::ReadGuestU8(name_va);
  if (first == 0xFFFFFFFFu) {
    return false;
  }
  out = borderlands::hooks::ReadGuestCString(name_va, kFNameEntryNameSize);
  return !out.empty() || first == 0;
}

inline std::string FormatFName(const FNameView& name, uint32_t gnames_tarray_va = 0) {
  if (!name.valid) {
    return "<unreadable FName>";
  }
  std::string text;
  if (!ResolveFNameString(name, gnames_tarray_va, text)) {
    return "<index=" + std::to_string(name.index) + " number=" +
           std::to_string(name.number) + ">";
  }
  if (name.number != 0) {
    text += "_" + std::to_string(name.number - 1);
  }
  return "'" + text + "' (index=" + std::to_string(name.index) +
         " number=" + std::to_string(name.number) + ")";
}

// ---------------------------------------------------------------------------
// UObject view + description
// ---------------------------------------------------------------------------

struct UObjectView {
  uint32_t address = 0;
  uint32_t vtable = 0;
  uint32_t hash_next = 0;
  uint32_t object_flags_low = 0;   // FQWord.A at +0x08
  uint32_t object_flags_high = 0;  // FQWord.B at +0x0C
  uint64_t object_flags = 0;       // low | (high << 32)
  uint32_t hash_outer_next = 0;
  uint32_t state_frame = 0;
  uint32_t linker = 0;
  uint32_t linker_index = 0;
  uint32_t internal_index = 0;  // UObject +0x20, GObjObjects slot index
  uint32_t net_index = 0;
  uint32_t outer = 0;
  FNameView name;
  uint32_t klass = 0;
  uint32_t archetype = 0;
  bool valid = false;
};

inline UObjectView ReadUObject(uint32_t guest_object) {
  UObjectView object;
  object.address = guest_object;
  if (!borderlands::hooks::IsReadableGuestRange(guest_object, kUObjectSize)) {
    return object;
  }
  object.vtable = borderlands::hooks::ReadGuestU32(guest_object + kUObjectVfTable);
  object.hash_next = borderlands::hooks::ReadGuestU32(guest_object + kUObjectHashNext);
  // FQWord is { A, B } with A the low word on both endiannesses; the
  // 2026-11-15 dump's +0x08=0x02000001 is the usual RF_Public|RF_HasStack low
  // word and +0x0C=0x00100000 the high word.
  object.object_flags_low =
      borderlands::hooks::ReadGuestU32(guest_object + kUObjectObjectFlags);
  object.object_flags_high =
      borderlands::hooks::ReadGuestU32(guest_object + kUObjectObjectFlags + 4);
  object.object_flags = static_cast<uint64_t>(object.object_flags_low) |
                        (static_cast<uint64_t>(object.object_flags_high) << 32);
  object.hash_outer_next =
      borderlands::hooks::ReadGuestU32(guest_object + kUObjectHashOuterNext);
  object.state_frame = borderlands::hooks::ReadGuestU32(guest_object + kUObjectStateFrame);
  object.linker = borderlands::hooks::ReadGuestU32(guest_object + kUObjectLinker);
  object.linker_index = borderlands::hooks::ReadGuestU32(guest_object + kUObjectLinkerIndex);
  object.internal_index =
      borderlands::hooks::ReadGuestU32(guest_object + kUObjectInternalIndex);
  object.net_index = borderlands::hooks::ReadGuestU32(guest_object + kUObjectNetIndex);
  object.outer = borderlands::hooks::ReadGuestU32(guest_object + kUObjectOuter);
  object.name = ReadFName(guest_object + kUObjectName);
  object.klass = borderlands::hooks::ReadGuestU32(guest_object + kUObjectClass);
  object.archetype = borderlands::hooks::ReadGuestU32(guest_object + kUObjectObjectArchetype);
  object.valid = true;
  return object;
}

namespace detail {

// Append " [Name]" for a referenced UObject, one level only. This deliberately
// does not walk the Outer chain: descriptions must stay bounded even when a
// corrupt Outer pointer happens to land in mapped memory.
inline void AppendReferencedObjectName(std::string& out, uint32_t guest_object,
                                       uint32_t gnames_tarray_va) {
  if (gnames_tarray_va == 0 || guest_object < borderlands::hooks::kMinGuestAddress) {
    return;
  }
  const UObjectView object = ReadUObject(guest_object);
  if (!object.valid) {
    return;
  }
  std::string name;
  if (!ResolveFNameString(object.name, gnames_tarray_va, name)) {
    return;
  }
  if (object.name.number != 0) {
    name += "_" + std::to_string(object.name.number - 1);
  }
  out += " [" + name + "]";
}

}  // namespace detail

// Example:
//   obj=42494CE0 class=408FC480 [WillowPawn] outer=405A5000 [WillowGame]
//   name='Foo_2' (index=9453 number=3) internal_index=00026BDC vtable=821F34A0
inline std::string DescribeUObject(uint32_t guest_object, uint32_t gnames_tarray_va = 0) {
  if (guest_object < borderlands::hooks::kMinGuestAddress) {
    return Hex32(guest_object) + " <null>";
  }
  const UObjectView object = ReadUObject(guest_object);
  if (!object.valid) {
    return Hex32(guest_object) + " <unreadable UObject>";
  }
  std::string out = "obj=" + Hex32(guest_object);
  out += " class=" + Hex32(object.klass);
  detail::AppendReferencedObjectName(out, object.klass, gnames_tarray_va);
  out += " outer=" + Hex32(object.outer);
  detail::AppendReferencedObjectName(out, object.outer, gnames_tarray_va);
  out += " name=";
  std::string name;
  if (ResolveFNameString(object.name, gnames_tarray_va, name)) {
    if (object.name.number != 0) {
      name += "_" + std::to_string(object.name.number - 1);
    }
    out += "'" + name + "'";
  } else {
    out += "<?>";
  }
  out += " (index=" + std::to_string(object.name.index) + " number=" +
         std::to_string(object.name.number) + ")";
  out += " internal_index=" + Hex32(object.internal_index);
  out += " vtable=" + Hex32(object.vtable);
  return out;
}

// ---------------------------------------------------------------------------
// UStruct / UFunction views
// ---------------------------------------------------------------------------

struct UStructView {
  UObjectView object;
  uint32_t next = 0;           // UField::Next
  uint32_t super_field = 0;    // UStruct::SuperStruct
  uint32_t children = 0;       // UStruct::Children (properties + functions)
  uint32_t property_size = 0;  // uint16
  uint32_t property_link = 0;  // UStruct::PropertyLink -> UProperty chain
  bool valid = false;
};

inline UStructView ReadUStruct(uint32_t guest_struct) {
  UStructView structure;
  if (!borderlands::hooks::IsReadableGuestRange(guest_struct, kUStructSize)) {
    return structure;
  }
  structure.object = ReadUObject(guest_struct);
  structure.next = borderlands::hooks::ReadGuestU32(guest_struct + kUFieldNext);
  structure.super_field = borderlands::hooks::ReadGuestU32(guest_struct + kUStructSuperStruct);
  structure.children = borderlands::hooks::ReadGuestU32(guest_struct + kUStructChildren);
  structure.property_size = ReadGuestU16(guest_struct + kUStructPropertySize);
  structure.property_link =
      borderlands::hooks::ReadGuestU32(guest_struct + kUStructPropertyLink);
  structure.valid = structure.object.valid;
  return structure;
}

struct UPropertyView {
  uint32_t address = 0;
  uint32_t next = 0;        // UProperty::PropertyLinkNext
  uint32_t array_dim = 0;   // 1 for a non-array property
  uint32_t element_size = 0;
  uint32_t offset = 0;      // byte offset inside the owning object
  FNameView name;           // UObject::Name (+0x2C)
  FNameView category;       // UProperty::Category (+0x54, editor category)
  bool valid = false;
};

inline UPropertyView ReadUProperty(uint32_t guest_property) {
  UPropertyView property;
  property.address = guest_property;
  if (!borderlands::hooks::IsReadableGuestRange(guest_property, kUPropertySize)) {
    return property;
  }
  property.name = ReadFName(guest_property + kUObjectName);
  property.category = ReadFName(guest_property + kUPropertyCategory);
  property.array_dim =
      borderlands::hooks::ReadGuestU32(guest_property + kUPropertyArrayDim);
  property.element_size =
      borderlands::hooks::ReadGuestU32(guest_property + kUPropertyElementSize);
  property.offset = borderlands::hooks::ReadGuestU32(guest_property + kUPropertyOffset);
  property.next =
      borderlands::hooks::ReadGuestU32(guest_property + kUPropertyPropertyLinkNext);
  property.valid = property.name.valid;
  return property;
}

// Bounded property walk over a UStruct/UClass and its SuperStruct chain.
//
// Follows PropertyLink -> PropertyLinkNext rather than UStruct::Children:
// Children also links UFunction/UEnum fields, whose UProperty offsets are
// meaningless. A level whose properties are not linked yet (PropertyLink null)
// contributes nothing, but the walk still climbs its SuperStruct, so a class
// reports its inherited properties too.
//
// visitor(property, gnames_tarray_va) returns false to stop early. The return
// value counts visited properties; kMaxClassProperties means truncated. Never
// more than kMaxClassSuperLevels levels or kMaxClassProperties properties are
// touched, and every read goes through ReadUStruct/ReadUProperty range checks.
template <typename Visitor>
inline std::size_t WalkClassProperties(uint32_t guest_class, uint32_t gnames_tarray_va,
                                       Visitor&& visitor) {
  std::size_t visited = 0;
  uint32_t level = guest_class;
  for (uint32_t depth = 0; depth < kMaxClassSuperLevels; ++depth) {
    if (level < borderlands::hooks::kMinGuestAddress) {
      break;
    }
    const UStructView structure = ReadUStruct(level);
    if (!structure.valid) {
      break;
    }
    uint32_t property = structure.property_link;
    while (visited < kMaxClassProperties &&
           property >= borderlands::hooks::kMinGuestAddress) {
      const UPropertyView view = ReadUProperty(property);
      if (!view.valid) {
        return visited;
      }
      ++visited;
      if (!visitor(view, gnames_tarray_va)) {
        return visited;
      }
      property = view.next;
    }
    level = structure.super_field;
  }
  return visited;
}

struct UFunctionView {
  UStructView structure;
  uint32_t function_flags = 0;
  uint32_t native_index = 0;
  uint32_t rep_offset = 0;
  FNameView friendly_name;
  uint32_t oper_precedence = 0;  // uint8
  uint32_t num_parms = 0;        // uint8
  uint32_t parms_size = 0;       // uint16
  uint32_t return_value_offset = 0;  // uint16
  uint32_t first_struct_with_defaults = 0;
  uint32_t func = 0;
  bool valid = false;
};

inline UFunctionView ReadUFunction(uint32_t guest_function) {
  UFunctionView function;
  if (!borderlands::hooks::IsReadableGuestRange(guest_function, kUFunctionSize)) {
    return function;
  }
  function.structure = ReadUStruct(guest_function);
  function.function_flags =
      borderlands::hooks::ReadGuestU32(guest_function + kUFunctionFunctionFlags);
  function.native_index = ReadGuestU16(guest_function + kUFunctionINative);
  function.rep_offset = ReadGuestU16(guest_function + kUFunctionRepOffset);
  function.friendly_name = ReadFName(guest_function + kUFunctionFriendlyName);
  function.oper_precedence = ReadGuestU8(guest_function + kUFunctionOperPrecedence);
  function.num_parms = ReadGuestU8(guest_function + kUFunctionNumParms);
  function.parms_size = ReadGuestU16(guest_function + kUFunctionParmsSize);
  function.return_value_offset = ReadGuestU16(guest_function + kUFunctionReturnValueOffset);
  function.first_struct_with_defaults =
      borderlands::hooks::ReadGuestU32(guest_function + kUFunctionFirstStructWithDefaults);
  function.func = borderlands::hooks::ReadGuestU32(guest_function + kUFunctionFunc);
  function.valid = function.structure.valid;
  return function;
}

inline std::string DescribeUFunction(uint32_t guest_function, uint32_t gnames_tarray_va = 0) {
  const UFunctionView function = ReadUFunction(guest_function);
  if (!function.valid) {
    return Hex32(guest_function) + " <unreadable UFunction>";
  }
  std::string out = DescribeUObject(guest_function, gnames_tarray_va);
  out += " friendly=" + FormatFName(function.friendly_name, gnames_tarray_va);
  out += " flags=" + Hex32(function.function_flags);
  out += " native=" + std::to_string(function.native_index);
  out += " parms=" + std::to_string(function.num_parms) + "/" +
         std::to_string(function.parms_size);
  out += " preced=" + std::to_string(function.oper_precedence);
  out += " firststruct=" + Hex32(function.first_struct_with_defaults);
  out += " func=" + Hex32(function.func);
  return out;
}

// ---------------------------------------------------------------------------
// FFrame view + description
// ---------------------------------------------------------------------------

struct FFrameView {
  uint32_t address = 0;
  uint32_t node = 0;  // UFunction*
  uint32_t object = 0;
  uint32_t code = 0;
  uint32_t locals = 0;
  uint32_t previous_frame = 0;
  uint32_t out_parms = 0;
  bool valid = false;
};

inline FFrameView ReadFFrame(uint32_t guest_frame) {
  FFrameView frame;
  frame.address = guest_frame;
  if (!borderlands::hooks::IsReadableGuestRange(guest_frame, kFFrameSize)) {
    return frame;
  }
  frame.node = borderlands::hooks::ReadGuestU32(guest_frame + kFFrameNode);
  frame.object = borderlands::hooks::ReadGuestU32(guest_frame + kFFrameObject);
  frame.code = borderlands::hooks::ReadGuestU32(guest_frame + kFFrameCode);
  frame.locals = borderlands::hooks::ReadGuestU32(guest_frame + kFFrameLocals);
  frame.previous_frame =
      borderlands::hooks::ReadGuestU32(guest_frame + kFFramePreviousFrame);
  frame.out_parms = borderlands::hooks::ReadGuestU32(guest_frame + kFFrameOutParms);
  frame.valid = true;
  return frame;
}

// Node is a UFunction in an executing frame; use DescribeUFunction(node, gnames)
// when the function-specific fields (FriendlyName/flags/native index) matter.
inline std::string DescribeFFrame(uint32_t guest_frame, uint32_t gnames_tarray_va = 0) {
  if (guest_frame < borderlands::hooks::kMinGuestAddress) {
    return Hex32(guest_frame) + " <null>";
  }
  const FFrameView frame = ReadFFrame(guest_frame);
  if (!frame.valid) {
    return Hex32(guest_frame) + " <unreadable FFrame>";
  }
  std::string out = "frame=" + Hex32(guest_frame);
  out += " code=" + Hex32(frame.code);
  out += " locals=" + Hex32(frame.locals);
  out += " prev=" + Hex32(frame.previous_frame);
  out += " outparms=" + Hex32(frame.out_parms);
  out += " node={" + DescribeUObject(frame.node, gnames_tarray_va) + "}";
  out += " object={" + DescribeUObject(frame.object, gnames_tarray_va) + "}";
  return out;
}

}  // namespace borderlands::ue3
