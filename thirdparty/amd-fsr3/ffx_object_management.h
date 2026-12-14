// This file is part of the FidelityFX SDK.
//
// Copyright (C) 2024 Advanced Micro Devices, Inc.
// 
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

#pragma once

#include <FidelityFX/host/ffx_types.h>
#include <FidelityFX/host/ffx_interface.h>

#if defined(__cplusplus)
extern "C" {
#endif  // #if defined(__cplusplus)

FFX_API void ffxSafeReleasePipeline(FfxInterface* backendInterface, FfxPipelineState* pipeline, FfxUInt32 effectContextId);
FFX_API void ffxSafeReleaseCopyResource(FfxInterface* backendInterface, FfxResourceInternal resource, FfxUInt32 effectContextId);
FFX_API void ffxSafeReleaseResource(FfxInterface* backendInterface, FfxResourceInternal resource, FfxUInt32 effectContextId);

#if defined(__cplusplus)
}
#endif  // #if defined(__cplusplus)

// Godot: FfxGpuJobDescription is about 72 KB here (its FfxPipelineState holds every binding slot with a 64 character name,
// and wchar_t is four bytes), so `= {}` zeroes and `=` copies all of that, several times for each job the SDK schedules.
// These build a job with only the parts a backend reads.
#if defined(__cplusplus)
#include <cstddef>
#include <cstring>

// A clear, copy, discard or barrier job: the header and the small descriptors zeroed, not the compute one.
static inline void ffxGodotInitSmallJob(FfxGpuJobDescription* job, FfxGpuJobType type)
{
    static_assert(sizeof(FfxClearFloatJobDescription) <= 64 && sizeof(FfxCopyJobDescription) <= 64 && sizeof(FfxBarrierDescription) <= 64 && sizeof(FfxDiscardJobDescription) <= 64, "a small job descriptor grew");
    memset(job, 0, offsetof(FfxGpuJobDescription, clearJobDescriptor) + 64);
    job->jobType = type;
}

// A compute job's pipeline: the counts and the bindings in use, not the unused slots.
static inline void ffxGodotCopyPipelineState(FfxPipelineState* dst, const FfxPipelineState* src)
{
    memcpy(dst, src, offsetof(FfxPipelineState, uavTextureBindings));
    memcpy(dst->uavTextureBindings, src->uavTextureBindings, src->uavTextureCount * sizeof(FfxResourceBinding));
    memcpy(dst->srvTextureBindings, src->srvTextureBindings, src->srvTextureCount * sizeof(FfxResourceBinding));
    memcpy(dst->srvBufferBindings, src->srvBufferBindings, src->srvBufferCount * sizeof(FfxResourceBinding));
    memcpy(dst->uavBufferBindings, src->uavBufferBindings, src->uavBufferCount * sizeof(FfxResourceBinding));
    memcpy(dst->constantBufferBindings, src->constantBufferBindings, src->constCount * sizeof(FfxResourceBinding));
    memcpy(dst->name, src->name, sizeof(dst->name));
}

// A compute job built in place: everything but the resource arrays, which the caller fills up to the pipeline's counts.
static inline FfxComputeJobDescription* ffxGodotInitComputeJob(FfxGpuJobDescription* job, const FfxPipelineState* pipeline)
{
    job->jobType = FFX_GPU_JOB_COMPUTE;
    job->jobLabel[0] = 0;
    FfxComputeJobDescription* compute = &job->computeJobDescriptor;
    ffxGodotCopyPipelineState(&compute->pipeline, pipeline);
    memset(compute->dimensions, 0, sizeof(compute->dimensions));
    compute->cmdArgument = {};
    compute->cmdArgumentOffset = 0;
    memset(compute->cbs, 0, sizeof(compute->cbs));
    return compute;
}
#endif  // #if defined(__cplusplus)
