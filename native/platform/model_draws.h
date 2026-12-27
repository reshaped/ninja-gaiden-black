#pragma once

#include "content/xpr.h"

struct D3DPushBuffer;
struct D3DResource;

namespace ngb
{
// Borrowed until the model is released. Copy into a frame before submission.
const content::XprResource &model_resource(D3DResource *resource);
const content::RecordedStrips &model_strips(D3DPushBuffer *commands);
// How many model files were bound so far, and the number that the count reached
// with the file of this resource. The device's own resources have the number 0.
// Another file can take the place of one that is gone, so an address alone does
// not name a resource for good.
unsigned models_loaded();
unsigned model_load(const D3DResource *resource);
} // namespace ngb
