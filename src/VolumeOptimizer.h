#pragma once

#include "VolumeProjection.h"

#include <functional>

namespace cloudvolume {

struct VolumeOptimizationOptions {
	int maxIterations = 12;
	int maxBacktracks = 8;
	double relativeTolerance = 1e-5;
};

struct VolumeOptimizationProgress {
	int iteration = 0;
	double stepSize = 0.0;
	double frontMse = 0.0;
	double sideMse = 0.0;

	double totalMse() const { return frontMse + sideMse; }
};

using VolumeOptimizationCallback = std::function<void(const VolumeOptimizationProgress &)>;

VolumeOptimizationProgress optimizeVolumeDensity(
	const ProjectionGrid & grid,
	const ProjectionImages & targetAlpha,
	const std::vector<bool> & carvedMask,
	std::vector<float> & density,
	const VolumeOptimizationOptions & options = {},
	const VolumeOptimizationCallback & onProgress = {});

} // namespace cloudvolume
