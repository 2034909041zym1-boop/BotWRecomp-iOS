#pragma once

#include <Metal/Metal.hpp>
#include <array>
#include <unordered_map>

#include "HW/Latte/Core/LatteConst.h"
#include "HW/Latte/ISA/LatteReg.h"

class MetalSamplerCache
{
public:
    MetalSamplerCache(class MetalRenderer* metalRenderer) : m_mtlr{metalRenderer} {}
    ~MetalSamplerCache();

    MTL::SamplerState* GetSamplerState(const LatteContextRegister& lcr, LatteConst::ShaderType shaderType, uint32 stageSamplerIndex, const _LatteRegisterSetSampler* samplerWords);

private:
    class MetalRenderer* m_mtlr;

    static constexpr size_t kLookasideSize = 128;
    struct LookasideEntry {
        uint64 key = 0;
        MTL::SamplerState* state = nullptr;
    };
    std::array<LookasideEntry, kLookasideSize> m_lookaside{};
    std::unordered_map<uint64, MTL::SamplerState*> m_samplerCache;

    uint64 CalculateSamplerHash(const LatteContextRegister& lcr, LatteConst::ShaderType shaderType, uint32 stageSamplerIndex, const _LatteRegisterSetSampler* samplerWords);
};
