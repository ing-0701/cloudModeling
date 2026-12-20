#pragma once

#include "VolumeProjection.h"

#include <functional>

namespace cloudvolume {

// 最適化条件
struct VolumeOptimizationOptions {
	// 最大反復回数
	int maxIterations = 12;
	// 1反復における更新候補の試行回数の上限
	int maxBacktracks = 8;

	// 誤差の相対的な改善量に基づく終了基準
	double relativeTolerance = 1e-5;
};

// 最適化の進行状況と誤差
struct VolumeOptimizationProgress {
	// 更新回数
	int iteration = 0;
	// 最適化のステップ幅、勾配をどれだけ反映させたかの数値
	double stepSize = 0.0;
	double frontMse = 0.0;
	double sideMse = 0.0;
	double topMse = 0.0;

	double totalMse() const { return frontMse + sideMse + topMse; }
};

using VolumeOptimizationCallback = std::function<void(const VolumeOptimizationProgress &)>;

// 実際に更新作業をする
VolumeOptimizationProgress optimizeVolumeDensity(
	const ProjectionGrid & grid,
	const ProjectionImages & targetAlpha,
	const std::vector<bool> & carvedMask,
	std::vector<float> & density,
	const VolumeOptimizationOptions & options = {},
	const VolumeOptimizationCallback & onProgress = {});

} // namespace cloudvolume
