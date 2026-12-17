#include "VolumeOptimizer.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace cloudvolume {
namespace {

struct ActiveRow {
	std::size_t voxelOffset;
	std::size_t frontOffset;
	std::size_t sideIndex;
	int firstX;
	int endX;
};

} // namespace

VolumeOptimizationProgress optimizeVolumeDensity(
	const ProjectionGrid & grid,
	const ProjectionImages & targetAlpha,
	const std::vector<bool> & carvedMask,
	std::vector<float> & density,
	const VolumeOptimizationOptions & options,
	const VolumeOptimizationCallback & onProgress) {

	if (carvedMask.size() != density.size()
		|| options.maxIterations < 0 || options.maxBacktracks < 1
		|| !std::isfinite(options.relativeTolerance)
		|| options.relativeTolerance < 0.0) {
		throw std::invalid_argument("Invalid volume optimization inputs.");
	}

	// 現在の生成アルゴリズムで得た密度場を、反復0として評価する。
	const auto initialSums = sumDensityAlongRays(grid, density);
	auto current = evaluateProjection(grid, initialSums, targetAlpha);
	VolumeOptimizationProgress progress {
		0, 0.0, current.frontMse, current.sideMse
	};
	if (onProgress) {
		onProgress(progress);
	}

	const std::size_t sliceSize = initialSums.front.size();
	std::vector<ActiveRow> rows;
	rows.reserve(initialSums.side.size());

	// 同じY・Zで並ぶX方向の行について、Carvingで残った両端を記録する。
	for (int z = 0; z < grid.depth; ++z) {
		for (int y = 0; y < grid.height; ++y) {
			const std::size_t frontOffset = grid.frontIndex(0, y);
			const std::size_t voxelOffset = static_cast<std::size_t>(z) * sliceSize + frontOffset;

			int firstX = 0;
			while (firstX < grid.width && !carvedMask[voxelOffset + firstX]) {
				++firstX;
			}
			if (firstX == grid.width) {
				continue;
			}

			int endX = grid.width;
			while (!carvedMask[voxelOffset + endX - 1]) {
				--endX;
			}

			rows.push_back({ voxelOffset, frontOffset, grid.sideIndex(z, y), firstX, endX });
		}
	}

	if (rows.empty() || progress.totalMse() == 0.0) {
		return progress;
	}

	// 行の途中にも穴があり得るので、各ボクセルのマスクを確認する。
	const auto visitActive = [&](const auto & visit) {
		for (const auto & row : rows) {
			for (int x = row.firstX; x < row.endX; ++x) {
				const std::size_t index = row.voxelOffset + x;
				if (carvedMask[index]) {
					visit(index, row.frontOffset + x, row.sideIndex);
				}
			}
		}
	};

	// 2本の視線の勾配を足し、更新候補を非負の範囲に射影する。
	const auto candidateDensity = [&](
									  std::size_t index, std::size_t front, std::size_t side, double step) {
		const double gradient = current.gradientByRaySum.front[front]
			+ current.gradientByRaySum.side[side];
		return static_cast<float>(std::max(0.0, density[index] - step * gradient));
	};

	// 画素数、減衰係数、視線の長さを使って初期ステップ幅を決める。
	const double frontFactor = grid.extinction * grid.voxelSizeZ;
	const double sideFactor = grid.extinction * grid.voxelSizeX;
	const double curvatureBound = 4.0 * (frontFactor * frontFactor * grid.depth / initialSums.front.size() + sideFactor * sideFactor * grid.width / initialSums.side.size());
	double step = 1.0 / curvatureBound;

	ProjectionImages trialSums;
	trialSums.front.resize(initialSums.front.size());
	trialSums.side.resize(initialSums.side.size());

	for (int iteration = 0; iteration < options.maxIterations; ++iteration) {
		const double oldError = current.totalMse();
		bool accepted = false;

		for (int attempt = 0; attempt < options.maxBacktracks; ++attempt) {
			std::fill(trialSums.front.begin(), trialSums.front.end(), 0.0);
			std::fill(trialSums.side.begin(), trialSums.side.end(), 0.0);

			// 候補の密度はその場で計算し、2方向の合計だけを保存する。
			visitActive([&](std::size_t index, std::size_t front, std::size_t side) {
				const float value = candidateDensity(index, front, side, step);
				trialSums.front[front] += value;
				trialSums.side[side] += value;
			});

			auto trial = evaluateProjection(grid, trialSums, targetAlpha);
			const double newError = trial.totalMse();

			if (std::isfinite(newError) && newError < oldError) {
				// 評価時と同じ勾配とステップ幅で候補を再計算し、確定する。
				visitActive([&](std::size_t index, std::size_t front, std::size_t side) {
					density[index] = candidateDensity(index, front, side, step);
				});

				current = std::move(trial);
				progress = {
					iteration + 1, step, current.frontMse, current.sideMse
				};
				if (onProgress) {
					onProgress(progress);
				}

				if (oldError - newError <= options.relativeTolerance * oldError) {
					return progress;
				}

				step *= 2.0;
				accepted = true;
				break;
			}

			step *= 0.5;
		}

		if (!accepted) {
			break;
		}
	}

	return progress;
}

} // namespace cloudvolume
