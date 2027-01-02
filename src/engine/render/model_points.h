// The surface of what was already sent to the video card, read back from it: nothing is kept in memory for who never asks.
#pragma once
#include "engine/render/model.h"
#include "engine/render/skin_points.h"

std::vector<char> readBack(ID3D11DeviceContext* x, ID3D11Buffer* b);  // empty: it could not
// cell: how far apart, in the size of the model. A whole body has them closer on the face.
std::vector<SkinPoint> pointsOf(ID3D11DeviceContext* x, const Model& m, float cell);
