#pragma once

#include <Metal/Metal.hpp>
#include <array>
#include <unordered_map>

#include "HW/Latte/ISA/LatteReg.h"

class MetalDepthStencilCache
{
public:
    MetalDepthStencilCache(class MetalRenderer* metalRenderer) : m_mtlr{metalRenderer} {}
    ~MetalDepthStencilCache();

    MTL::DepthStencilState* GetDepthStencilState(const LatteContextRegister& lcr);

private:
    class MetalRenderer* m_mtlr;

    static constexpr size_t kLookasideSize = 64;
    struct LookasideEntry {
        uint64 key = 0;
        MTL::DepthStencilState* state = nullptr;
    };
    std::array<LookasideEntry, kLookasideSize> m_lookaside{};
    std::unordered_map<uint64, MTL::DepthStencilState*> m_depthStencilCache;

    uint64 CalculateDepthStencilHash(const LatteContextRegister& lcr);
};
