// Speed Racer: lets the host program see what the game puts in video memory and give back a better texture.
#pragma once
#include "gs_renderer.hpp"
namespace ParallelGS
{
struct TextureReplacer
{
	virtual ~TextureReplacer() = default;
	// The game sent an image to video memory, or moved one inside it.
	virtual void upload(const CopyDescriptor &copy) = 0;
	virtual void move(const CopyDescriptor &copy) = 0;
	// The game loaded a palette; textures refer to it by this number.
	virtual void palette(uint32_t instance, const PaletteUploadDescriptor &desc) = 0;
	// Returns the whole texture (not only the part a region clamp leaves visible), or nothing.
	virtual Vulkan::ImageHandle find(const TextureDescriptor &desc) = 0;
	// 1 for the paint of a car, 2 for what the game reflects on it, 0 for everything else.
	virtual int paint(const TextureDescriptor &) { return 0; }
	// Changes whenever find() may answer differently for the same texture.
	virtual uint32_t generation() const = 0;
	// What stands in the way of the sun on a track in space (1 to 4): how far along its light the first thing is met, seen from the sun. Nothing while it is not there.
	virtual Vulkan::ImageHandle shadow(int) { return {}; }
};
// The renderer's own textures are written by its shaders; replacements never are.
static inline bool is_replacement(const Vulkan::Image &img)
{
	// The renderer's own textures are written by a shader and can be copied; a replacement is never both.
	constexpr VkImageUsageFlags own = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	return (img.get_create_info().usage & own) != own;
}
}
