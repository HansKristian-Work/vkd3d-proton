
/*
 * Copyright 2024 NVIDIA Corporation
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#define VKD3D_DBG_CHANNEL VKD3D_DBG_CHANNEL_API
#include "d3d12_crosstest.h"
#include "vkd3d_command_queue_vkd3d_ext.h"

void test_vkd3d_dxvk_cmdbuf_interop(void)
{
    PFN_vkCmdUpdateBuffer pfn_vkCmdUpdateBuffer;
    ID3D12DXVKInteropDevice1 *interop_device;
    ID3D12GraphicsCommandList *command_list;
    ID3D12CommandAllocator *allocator;
    VkPhysicalDevice vkPhysicalDevice;
    struct resource_readback rb;
    struct test_context context;
    ID3D12CommandQueue *queue;
    VkCommandBuffer vkCmdBuf;
    ID3D12Resource *buffer;
    ID3D12Device *device;
    VkInstance vkInstance;
    unsigned int value;
    VkDevice vkDevice;
    VkFormat format;
    UINT64 vkBuffer;
    UINT64 offset;
    HRESULT hr;

    static const unsigned int data_values[] = {0xdeadbeef, 0xf00baa, 0xdeadbeef, 0xf00baa};
    static const uint32_t update_data[3] = { 0x1020304, 0xc0d0e0f, 0x5060708};

    // Initialize pointer to GDPA function
    if (!init_vulkan_loader())
        return;

    if (!init_test_context(&context, NULL))
        return;

    device = context.device;

    if (FAILED(hr = ID3D12Device_QueryInterface(device,
            &IID_ID3D12DXVKInteropDevice1, (void **)&interop_device)))
    {
        skip("ID3D12DXVKInteropDevice1 not implemented.\n");
        destroy_test_context(&context);
        return;
    }

    if (FAILED(hr = ID3D12DXVKInteropDevice1_GetVulkanHandles(interop_device,
        &vkInstance,
        &vkPhysicalDevice,
        &vkDevice)))
    {
        ok(hr == S_OK, "ID3D12DXVKInteropDevice1_GetVulkanHandles failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    pfn_vkCmdUpdateBuffer = (PFN_vkCmdUpdateBuffer)pfn_vkGetDeviceProcAddr(vkDevice, "vkCmdUpdateBuffer");
    if (!pfn_vkCmdUpdateBuffer)
    {
        ok(pfn_vkCmdUpdateBuffer, "vkCmdUpdateBuffer not found.\n");
        destroy_test_context(&context);
        return;
    }

    if (FAILED(hr = ID3D12DXVKInteropDevice1_CreateInteropCommandAllocator(interop_device,
        D3D12_COMMAND_LIST_TYPE_DIRECT,
        VK_QUEUE_FAMILY_IGNORED,
        &allocator)))
    {
        ok(hr == S_OK, "ID3D12DXVKInteropDevice1_CreateInteropCommandAllocator failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    if (FAILED(hr = ID3D12Device_CreateCommandList(device, 0, D3D12_COMMAND_LIST_TYPE_DIRECT,
            allocator, NULL, &IID_ID3D12GraphicsCommandList, (void **)&command_list)))
    {
        ok(hr == S_OK, "ID3D12Device_CreateCommandList failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    if (FAILED(hr = ID3D12DXVKInteropDevice1_BeginVkCommandBufferInterop(interop_device,
        (ID3D12CommandList*)command_list,
        &vkCmdBuf)))
    {
        ok(hr == S_OK, "ID3D12DXVKInteropDevice1_BeginVulkanCmdHandles failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    queue = context.queue;

    // Create a D3D12 Buffer
    buffer = create_default_buffer(device,
                sizeof(data_values),
                D3D12_RESOURCE_FLAG_NONE,
                D3D12_RESOURCE_STATE_COPY_DEST);
    upload_buffer_data(buffer, 0, sizeof(data_values), data_values, queue, command_list);
    reset_command_list(command_list, allocator);


    // Export it to VK and use VK functions to manipulate it
    ID3D12DXVKInteropDevice1_GetVulkanResourceInfo1(interop_device,
        buffer,
        &vkBuffer,
        &offset,
        &format);

    // Update in the pattern 0 1 - 2
    pfn_vkCmdUpdateBuffer(vkCmdBuf, (VkBuffer)vkBuffer, 0, sizeof(data_values[0]) * 2, &update_data[0]);
    pfn_vkCmdUpdateBuffer(vkCmdBuf, (VkBuffer)vkBuffer, sizeof(data_values[0]) * 3, sizeof(data_values[0]), &update_data[2]);

    if (FAILED(hr = ID3D12DXVKInteropDevice1_EndVkCommandBufferInterop(interop_device,
        (ID3D12CommandList*)command_list)))
    {
        ok(hr == S_OK, "ID3D12DXVKInteropDevice1_EndVulkanCmdHandles failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    // Back to D3D12 logic, close the command list + execute it
    hr = ID3D12GraphicsCommandList_Close(command_list);
    ok(hr == S_OK, "Got unexpected hr %#x.\n", (int)hr);
    exec_command_list(queue, command_list);
    wait_queue_idle(device, queue);
    reset_command_list(command_list, allocator);


    // Validate data
    get_buffer_readback_with_command_list(buffer, DXGI_FORMAT_R32_UINT, &rb, queue, command_list);
    value = get_readback_uint(&rb, 0, 0, 0);
    ok(value == update_data[0], "Got unexpected value %#x, expected %#x.\n", value, update_data[0]);
    value = get_readback_uint(&rb, 1, 0, 0);
    ok(value == update_data[1], "Got unexpected value %#x, expected %#x.\n", value, update_data[1]);
    value = get_readback_uint(&rb, 2, 0, 0);
    ok(value == data_values[2], "Got unexpected value %#x, expected %#x.\n", value, data_values[2]);
    value = get_readback_uint(&rb, 3, 0, 0);
    ok(value == update_data[2], "Got unexpected value %#x, expected %#x.\n", value, update_data[2]);
    release_resource_readback(&rb);
    reset_command_list(command_list, allocator);

    ID3D12Resource_Release(buffer);
    ID3D12GraphicsCommandList_Release(command_list);
    ID3D12CommandAllocator_Release(allocator);
    ID3D12DXVKInteropDevice1_Release(interop_device);
    destroy_test_context(&context);
}

void test_vkd3d_out_of_band_interop(void)
{
    /* Just verify that it doesn't explode. */
    D3D12_COMMAND_QUEUE_DESC queue_desc;
    ID3D12CommandQueueExt *queue_ext;
    ID3D12CommandQueue *queues[2];
    struct test_context context;
    unsigned int i;

    if (!init_compute_test_context(&context))
        return;

    memset(&queue_desc, 0, sizeof(queue_desc));
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    for (i = 0; i < ARRAY_SIZE(queues); i++)
        ID3D12Device_CreateCommandQueue(context.device, &queue_desc, &IID_ID3D12CommandQueue, (void**)&queues[i]);

    for (i = 0; i < ARRAY_SIZE(queues); i++)
    {
        if (SUCCEEDED(ID3D12CommandQueue_QueryInterface(queues[i], &IID_ID3D12CommandQueueExt, (void **)&queue_ext)))
        {
            ID3D12CommandQueueExt_NotifyOutOfBandCommandQueue(queue_ext, D3D12_OUT_OF_BAND_CQ_TYPE_PRESENT);
            ID3D12CommandQueueExt_Release(queue_ext);
        }
    }

    for (i = 0; i < ARRAY_SIZE(queues); i++)
        ID3D12CommandQueue_Release(queues[i]);

    destroy_test_context(&context);
}

void test_vkd3d_out_of_band_zeroed_memory(void)
{
    /* New memory is cleared on an internal queue. Verify that out of band queues wait for it. */
    ID3D12Resource *upload_buffer, *src_buffer, *dst_buffer, *buffer;
    ID3D12GraphicsCommandList *command_list;
    ID3D12CommandQueue *async_queues[4];
    ID3D12CommandAllocator *allocator;
    ID3D12Fence *fence, *async_fence;
    ID3D12CommandQueueExt *queue_ext;
    struct test_context_desc desc;
    struct resource_readback rb;
    struct test_context context;
    ID3D12CommandQueue *queue;
    unsigned int value;
    unsigned int i;
    HRESULT hr;

    static const unsigned int upload_data = 0xdeadbeef;
    static const UINT64 copy_size = 64 * 1024 * 1024;

    memset(&desc, 0, sizeof(desc));
    desc.no_render_target = true;
    if (!init_test_context(&context, &desc))
        return;

    upload_buffer = create_upload_buffer(context.device, sizeof(upload_data), &upload_data);
    src_buffer = create_default_buffer(context.device, copy_size, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    dst_buffer = create_default_buffer(context.device, copy_size, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);

    hr = ID3D12Device_CreateFence(context.device, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&fence);
    ok(hr == S_OK, "Failed to create fence, hr %#x.\n", (int)hr);
    hr = ID3D12Device_CreateFence(context.device, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&async_fence);
    ok(hr == S_OK, "Failed to create fence, hr %#x.\n", (int)hr);

    hr = ID3D12Device_CreateCommandAllocator(context.device, D3D12_COMMAND_LIST_TYPE_COMPUTE,
            &IID_ID3D12CommandAllocator, (void **)&allocator);
    ok(hr == S_OK, "Failed to create command allocator, hr %#x.\n", (int)hr);
    hr = ID3D12Device_CreateCommandList(context.device, 0, D3D12_COMMAND_LIST_TYPE_COMPUTE,
            allocator, NULL, &IID_ID3D12GraphicsCommandList, (void **)&command_list);
    ok(hr == S_OK, "Failed to create command list, hr %#x.\n", (int)hr);

    for (i = 0; i < ARRAY_SIZE(async_queues); i++)
    {
        async_queues[i] = create_command_queue(context.device,
                D3D12_COMMAND_LIST_TYPE_COMPUTE, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL);
    }

    queue = create_command_queue(context.device,
            D3D12_COMMAND_LIST_TYPE_COMPUTE, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL);

    if (SUCCEEDED(ID3D12CommandQueue_QueryInterface(queue, &IID_ID3D12CommandQueueExt, (void **)&queue_ext)))
    {
        ID3D12CommandQueueExt_NotifyOutOfBandCommandQueue(queue_ext, D3D12_OUT_OF_BAND_CQ_TYPE_RENDER);
        ID3D12CommandQueueExt_Release(queue_ext);
    }

    /* Delay the clear by having all async queues wait for graphics work, since they can share the internal queue. */
    for (i = 0; i < 100; i++)
        ID3D12GraphicsCommandList_CopyBufferRegion(context.list, dst_buffer, 0, src_buffer, 0, copy_size);
    hr = ID3D12GraphicsCommandList_Close(context.list);
    ok(hr == S_OK, "Failed to close command list, hr %#x.\n", (int)hr);
    exec_command_list(context.queue, context.list);
    queue_signal(context.queue, fence, 1);

    for (i = 0; i < ARRAY_SIZE(async_queues); i++)
    {
        /* The wait is only submitted along with the signal. */
        queue_wait(async_queues[i], fence, 1);
        queue_signal(async_queues[i], async_fence, i + 1);
    }

    /* Submission is threaded, make sure that the waits come first. */
    vkd3d_sleep(2);

    buffer = create_default_buffer(context.device, 64 * 1024, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    ID3D12GraphicsCommandList_CopyBufferRegion(command_list, buffer, 0, upload_buffer, 0, sizeof(upload_data));
    hr = ID3D12GraphicsCommandList_Close(command_list);
    ok(hr == S_OK, "Failed to close command list, hr %#x.\n", (int)hr);
    exec_command_list(queue, command_list);
    wait_queue_idle(context.device, queue);
    wait_queue_idle(context.device, context.queue);
    reset_command_list(context.list, context.allocator);

    get_buffer_readback_with_command_list(buffer, DXGI_FORMAT_R32_UINT, &rb, context.queue, context.list);
    value = get_readback_uint(&rb, 0, 0, 0);
    ok(value == upload_data, "Got unexpected value %#x, expected %#x.\n", value, upload_data);
    release_resource_readback(&rb);

    ID3D12Resource_Release(buffer);
    ID3D12CommandQueue_Release(queue);
    for (i = 0; i < ARRAY_SIZE(async_queues); i++)
        ID3D12CommandQueue_Release(async_queues[i]);
    ID3D12GraphicsCommandList_Release(command_list);
    ID3D12CommandAllocator_Release(allocator);
    ID3D12Fence_Release(async_fence);
    ID3D12Fence_Release(fence);
    ID3D12Resource_Release(dst_buffer);
    ID3D12Resource_Release(src_buffer);
    ID3D12Resource_Release(upload_buffer);
    destroy_test_context(&context);
}
