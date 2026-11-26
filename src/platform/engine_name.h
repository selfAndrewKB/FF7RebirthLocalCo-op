#pragma once

// Engine names (FName) by their text, through UE4SS's name table: the 8 bytes as the engine keeps them (the index, then
// the number), as the game passes them.

#define RC_UNREAL_DISABLE_PROPERTY_DEPRECATION_WARNINGS
#define RC_UNREAL_DISABLE_CLASS_DEPRECATION_WARNINGS
#include <Unreal/NameTypes.hpp>

#include "platform/guarded.h"

#include <cstdint>

namespace lss::platform {

/// The 8 bytes of the engine name whose text is `text`; `find` says whether a missing name is added. May throw (UE4SS
/// name table).
inline std::uint64_t EngineNameValue(const wchar_t* text, RC::Unreal::EFindName find)
{
    const RC::Unreal::FName name(text, find);
    const std::uint64_t index  = name.GetComparisonIndex();
    const std::uint64_t number = static_cast<std::uint32_t>(name.GetNumber());
    return index | (number << 32);
}

/// MakeName's lookup: a free function so CallGuarded catches a fault in the name table.
inline void MakeNameInto(const wchar_t* text, std::uint64_t* out) noexcept
try
{
    *out = EngineNameValue(text, RC::Unreal::FNAME_Add);
}
catch (...)
{
    *out = 0;
}

/// The 8 bytes of the engine name whose text is `text`, added if the engine has none yet; 0 when the lookup faulted or
/// threw.
inline std::uint64_t MakeName(const wchar_t* text) noexcept
{
    std::uint64_t name = 0;
    return CallGuarded(&MakeNameInto, text, &name) ? name : 0;
}

}  // namespace lss::platform
