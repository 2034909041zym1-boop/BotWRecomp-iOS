#pragma once

#include <Metal/Metal.hpp>

#include "Cafe/HW/Latte/Core/LatteTexture.h"
#include "HW/Latte/ISA/LatteReg.h"
#include "util/ChunkedHeap/ChunkedHeap.h"

class LatteTextureMtl : public LatteTexture
{
public:
	LatteTextureMtl(class MetalRenderer* mtlRenderer, Latte::E_DIM dim, MPTR physAddress, MPTR physMipAddress, Latte::E_GX2SURFFMT format, uint32 width, uint32 height, uint32 depth, uint32 pitch, uint32 mipLevels,
		uint32 swizzle, Latte::E_HWTILEMODE tileMode, bool isDepth);
	~LatteTextureMtl();

	MTL::Texture* GetTexture() const {
	    return m_texture;
	}

	void AllocateOnHost() override;
	void EnablePixelFormatView(class LatteTextureViewMtl* skipView = nullptr, MTL::PixelFormat requestedFormat = MTL::PixelFormatInvalid);

	bool m_isAlternateFormat{}; // true if Metal pixel format does not 1:1 match Latte format

	struct PendingClear
	{
		bool active = false;
		bool isDepth = false;
		bool clearDepth = false;
		bool clearStencil = false;
		sint32 slice = 0;
		sint32 mip = 0;
		float r = 0.0f;
		float g = 0.0f;
		float b = 0.0f;
		float a = 0.0f;
		float depth = 0.0f;
		uint32 stencil = 0;
	};
	PendingClear m_pendingClear{};

protected:
	LatteTextureView* CreateView(Latte::E_DIM dim, Latte::E_GX2SURFFMT format, sint32 firstMip, sint32 mipCount, sint32 firstSlice, sint32 sliceCount) override;

private:
	class MetalRenderer* m_mtlr;

	MTL::Texture* m_texture;
};
