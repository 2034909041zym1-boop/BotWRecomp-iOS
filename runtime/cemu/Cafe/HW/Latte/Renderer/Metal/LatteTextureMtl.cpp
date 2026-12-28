#include "Cafe/HW/Latte/Renderer/Metal/LatteTextureMtl.h"
#include "Cafe/HW/Latte/Renderer/Metal/LatteTextureViewMtl.h"
#include "Cafe/HW/Latte/Renderer/Metal/CachedFBOMtl.h"
#include "Cafe/HW/Latte/Renderer/Metal/MetalRenderer.h"
#include "Cafe/HW/Latte/Renderer/Metal/LatteToMtl.h"

LatteTextureMtl::LatteTextureMtl(class MetalRenderer* mtlRenderer, Latte::E_DIM dim, MPTR physAddress, MPTR physMipAddress, Latte::E_GX2SURFFMT format, uint32 width, uint32 height, uint32 depth, uint32 pitch, uint32 mipLevels, uint32 swizzle,
	Latte::E_HWTILEMODE tileMode, bool isDepth)
	: LatteTexture(dim, physAddress, physMipAddress, format, width, height, depth, pitch, mipLevels, swizzle, tileMode, isDepth), m_mtlr(mtlRenderer)
{
    NS_STACK_SCOPED MTL::TextureDescriptor* desc = MTL::TextureDescriptor::alloc()->init();
    desc->setStorageMode(MTL::StorageModePrivate);
    //desc->setCpuCacheMode(MTL::CPUCacheModeWriteCombined);

	sint32 effectiveBaseWidth = width;
	sint32 effectiveBaseHeight = height;
	sint32 effectiveBaseDepth = depth;
	if (overwriteInfo.hasResolutionOverwrite)
	{
		effectiveBaseWidth = overwriteInfo.width;
		effectiveBaseHeight = overwriteInfo.height;
		effectiveBaseDepth = overwriteInfo.depth;
	}
	effectiveBaseWidth = std::max(1, effectiveBaseWidth);
	effectiveBaseHeight = std::max(1, effectiveBaseHeight);
	effectiveBaseDepth = std::max(1, effectiveBaseDepth);

	MTL::TextureType textureType;
	switch (dim)
    {
    case Latte::E_DIM::DIM_1D:
        textureType = MTL::TextureType1D;
        effectiveBaseHeight = 1;
        break;
    case Latte::E_DIM::DIM_2D:
    case Latte::E_DIM::DIM_2D_MSAA:
        textureType = MTL::TextureType2D;
        break;
    case Latte::E_DIM::DIM_2D_ARRAY:
        textureType = MTL::TextureType2DArray;
        break;
    case Latte::E_DIM::DIM_3D:
        textureType = MTL::TextureType3D;
        break;
    case Latte::E_DIM::DIM_CUBEMAP:
        cemu_assert_debug(effectiveBaseDepth % 6 == 0 && "cubemaps must have an array length multiple of 6");

        textureType = MTL::TextureTypeCubeArray;
        break;
    default:
        cemu_assert_unimplemented();
        textureType = MTL::TextureType2D;
        break;
    }
    desc->setTextureType(textureType);

    // Clamp mip levels
    mipLevels = std::min(mipLevels, (uint32)maxPossibleMipLevels);
    mipLevels = std::max(mipLevels, (uint32)1);

	desc->setWidth(effectiveBaseWidth);
	desc->setHeight(effectiveBaseHeight);
	desc->setMipmapLevelCount(mipLevels);

	if (textureType == MTL::TextureType3D)
	{
		desc->setDepth(effectiveBaseDepth);
	}
	else if (textureType == MTL::TextureTypeCubeArray)
	{
		desc->setArrayLength(effectiveBaseDepth / 6);
	}
	else if (textureType == MTL::TextureType2DArray)
	{
		desc->setArrayLength(effectiveBaseDepth);
	}

	auto pixelFormat = GetMtlPixelFormat(format, isDepth);
	m_isAlternateFormat = GetMtlPixelFormatInfo(format, isDepth).isAlternateFormat;
	desc->setPixelFormat(pixelFormat);

	// Omit MTLTextureUsagePixelFormatView on renderable textures (except combined depth-stencil)
	// so Apple Silicon hardware lossless framebuffer compression stays enabled.
	// Non-renderable textures (BCn, static UI/font/mask textures) keep PixelFormatView upfront
	// at zero bandwidth cost because they are frequently sampled with custom swizzles or views;
	// renderable textures lazily promote via EnablePixelFormatView() if a non-identity swizzle,
	// different textureType, or cross-format view is ever requested.
	const bool renderable = FormatIsRenderable(format);
	MTL::TextureUsage usage = MTL::TextureUsageShaderRead;
	if (renderable)
		usage |= MTL::TextureUsageRenderTarget;
	if (!renderable || (isDepth && GetMtlPixelFormatInfo(format, true).hasStencil))
		usage |= MTL::TextureUsagePixelFormatView;
	desc->setUsage(usage);

	m_texture = mtlRenderer->GetDevice()->newTexture(desc);
}

LatteTextureMtl::~LatteTextureMtl()
{
	if (m_pendingClear.active)
		m_mtlr->OnTextureDestroyed(this);
	m_texture->release();
}

void LatteTextureMtl::EnablePixelFormatView(LatteTextureViewMtl* skipView, MTL::PixelFormat requestedFormat)
{
	(void)requestedFormat;
	if (!m_texture || (m_texture->usage() & MTL::TextureUsagePixelFormatView))
		return;

	m_mtlr->FlushPendingClear(this);

	NS_STACK_SCOPED MTL::TextureDescriptor* desc = MTL::TextureDescriptor::alloc()->init();
	desc->setStorageMode(m_texture->storageMode());
	desc->setTextureType(m_texture->textureType());
	desc->setPixelFormat(m_texture->pixelFormat());
	desc->setWidth(m_texture->width());
	desc->setHeight(m_texture->height());
	desc->setDepth(m_texture->depth());
	desc->setMipmapLevelCount(m_texture->mipmapLevelCount());
	desc->setArrayLength(m_texture->arrayLength());
	desc->setUsage(m_texture->usage() | MTL::TextureUsagePixelFormatView);

	MTL::Texture* newTex = m_mtlr->GetDevice()->newTexture(desc);
	if (!newTex)
		return;

	auto* blit = m_mtlr->GetBlitCommandEncoder();
	const NS::UInteger mips = m_texture->mipmapLevelCount();
	const NS::UInteger slices = m_texture->arrayLength() * (m_texture->textureType() == MTL::TextureTypeCube || m_texture->textureType() == MTL::TextureTypeCubeArray ? 6u : 1u);
	for (NS::UInteger s = 0; s < slices; ++s)
	{
		for (NS::UInteger m = 0; m < mips; ++m)
		{
			NS::UInteger mw = std::max<NS::UInteger>(1, m_texture->width() >> m);
			NS::UInteger mh = std::max<NS::UInteger>(1, m_texture->height() >> m);
			NS::UInteger md = std::max<NS::UInteger>(1, m_texture->depth() >> m);
			blit->copyFromTexture(m_texture, s, m, MTL::Origin(0, 0, 0), MTL::Size(mw, mh, md), newTex, s, m, MTL::Origin(0, 0, 0));
		}
	}

	m_texture->release();
	m_texture = newTex;

	// Rebuild all existing Metal texture views and refresh every CachedFBOMtl referencing them
	// so no view or FBO remains orphaned on the old MTL::Texture.
	for (auto* baseView : views)
	{
		auto* viewMtl = static_cast<LatteTextureViewMtl*>(baseView);
		if (viewMtl == skipView)
			continue;
		viewMtl->RebuildViews();
		for (auto* fbo : viewMtl->list_associatedFbo)
		{
			static_cast<CachedFBOMtl*>(fbo)->RefreshAttachmentTextures();
		}
	}
	m_mtlr->InvalidateBoundTextureCache();
}

LatteTextureView* LatteTextureMtl::CreateView(Latte::E_DIM dim, Latte::E_GX2SURFFMT format, sint32 firstMip, sint32 mipCount, sint32 firstSlice, sint32 sliceCount)
{
	cemu_assert_debug(mipCount > 0);
	cemu_assert_debug(sliceCount > 0);
	cemu_assert_debug((firstMip + mipCount) <= this->mipLevels);
	cemu_assert_debug((firstSlice + sliceCount) <= this->depth);

	return new LatteTextureViewMtl(m_mtlr, this, dim, format, firstMip, mipCount, firstSlice, sliceCount);
}

// TODO: lazy allocation?
void LatteTextureMtl::AllocateOnHost()
{
	// The texture is already allocated
}
