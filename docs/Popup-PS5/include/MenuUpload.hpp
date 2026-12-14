#pragma once
#include "MenuAtlas.hpp"
#include <vulkan/vulkan.h>
namespace menu_ps5 {
inline VkImageCreateInfo imageInfo() {
    VkImageCreateInfo img{};
    img.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    img.imageType=VK_IMAGE_TYPE_2D;
    img.format=VK_FORMAT_R8G8B8A8_UNORM;
    img.extent={Width, Height, 1};
    img.mipLevels=1;
    img.arrayLayers=1;
    img.samples=VK_SAMPLE_COUNT_1_BIT;
    img.tiling=VK_IMAGE_TILING_OPTIMAL;
    img.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    img.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
    img.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    return img;
}
// Initial upload only. Record outside a render pass, on the graphics queue.
// Caller owns memory, staging lifetime, fence, view, descriptor and submission.
inline void recordUpload(VkCommandBuffer cmd,VkBuffer staging,VkImage image,
                         VkDeviceSize offset=0) {
    VkImageMemoryBarrier b{};
    b.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    b.image=image;
    b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    b.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0,0,nullptr,0,nullptr,1,&b);
    VkBufferImageCopy copy{};
    copy.bufferOffset=offset;
    copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
    copy.imageExtent={Width,Height,1};
    vkCmdCopyBufferToImage(cmd,staging,image,b.newLayout,1,&copy);
    b.oldLayout=b.newLayout;
    b.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0,0,nullptr,0,nullptr,1,&b);
}
} // namespace menu_ps5
