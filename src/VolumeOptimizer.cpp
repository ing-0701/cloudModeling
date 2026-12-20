#include "VolumeOptimizer.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace cloudvolume {
namespace {

// Carvingで残されたボクセルが存在するX方向の行の情報
// y, zを固定してxを指定するだけで様々な値を簡単に取得できるようにするための構造体
struct ActiveRow {
	// z * width * height + y * width ( + x をして使う)
	std::size_t voxelOffset;
	// y * width ( + x をして使う)
	std::size_t frontOffset;
	// y * depth + z
	std::size_t sideIndex;
	// z * width ( + x をして使う)
	std::size_t topOffset;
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
	// 最初の勾配とMSE(誤差)
	auto current = evaluateProjection(grid, initialSums, targetAlpha);

	VolumeOptimizationProgress progress {
		0, 0.0, current.frontMse, current.sideMse, current.topMse
	};
	// 最初のprogressを使う関数が渡されていたらそれを呼び出す
	if (onProgress) {
		onProgress(progress);
	}

	// あるzに対応するXY平面一枚分のボクセル数
	const std::size_t sliceSize = initialSums.front.size();
	std::vector<ActiveRow> rows;
	// 値を入れるより先にメモリを確保する処理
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

			rows.push_back({ voxelOffset, frontOffset, grid.sideIndex(z, y), grid.topIndex(0, z), firstX, endX });
		}
	}

	if (rows.empty() || progress.totalMse() == 0.0) {
		return progress;
	}

	// 行の途中にも穴があり得るので、各ボクセルのマスクを確認する
	// carvingの結果残った全てのボクセルに対し関数visitを実行する
	const auto visitActive = [&](const auto & visit) {
		for (const auto & row : rows) {
			for (int x = row.firstX; x < row.endX; ++x) {
				const std::size_t index = row.voxelOffset + x;
				if (carvedMask[index]) {
					visit(index, row.frontOffset + x, row.sideIndex, row.topOffset + x);
				}
			}
		}
	};

	// 3本の視線の勾配を足し、結果的にそのボクセルの勾配が正なのか負なのか判断
	// ステップも使って実際に密度を変更し、密度が負になったら0にクランプ
	const auto candidateDensity = [&](
									  std::size_t index, std::size_t front, std::size_t side, std::size_t top, double step) {
		const double gradient = current.gradientByRaySum.front[front]
			+ current.gradientByRaySum.side[side] + current.gradientByRaySum.top[top];
		return static_cast<float>(std::max(0.0, density[index] - step * gradient));
	};

	// 画素数、減衰係数、視線の長さを使って初期ステップ幅を決める。
	// Factorは減衰係数とボクセルの厚みの積
	const double frontFactor = grid.extinction * grid.voxelSizeZ;
	const double sideFactor = grid.extinction * grid.voxelSizeX;
	const double topFactor = grid.extinction * grid.voxelSizeY;
	// 目的関数の曲率の大きさの上限(どんなに大きくても曲率はこの値を超えない)
	const double curvatureBound = 4.0 * (
		frontFactor * frontFactor * grid.depth / initialSums.front.size() +
		sideFactor * sideFactor * grid.width / initialSums.side.size() +
		topFactor * topFactor * grid.height / initialSums.top.size());
	// 曲率が大きいほど、変化が生じやすいのでステップは小さく
	double step = 1.0 / curvatureBound;

	ProjectionImages trialSums;
	trialSums.front.resize(initialSums.front.size());
	trialSums.side.resize(initialSums.side.size());
	trialSums.top.resize(initialSums.top.size());

	// 以下の3重ループについてはまだ未確認
	for (int iteration = 0; iteration < options.maxIterations; ++iteration) {
		const double oldError = current.totalMse();
		bool accepted = false;

		for (int attempt = 0; attempt < options.maxBacktracks; ++attempt) {
			std::fill(trialSums.front.begin(), trialSums.front.end(), 0.0);
			std::fill(trialSums.side.begin(), trialSums.side.end(), 0.0);
			std::fill(trialSums.top.begin(), trialSums.top.end(), 0.0);

			// 候補の密度はその場で計算し、3方向の合計だけを保存する。
			visitActive([&](std::size_t index, std::size_t front, std::size_t side, std::size_t top) {
				const float value = candidateDensity(index, front, side, top, step);
				trialSums.front[front] += value;
				trialSums.side[side] += value;
				trialSums.top[top] += value;
			});

			// 密度が決まったので、ターゲット画像と比較してみる
			auto trial = evaluateProjection(grid, trialSums, targetAlpha);
			const double newError = trial.totalMse();

			if (std::isfinite(newError) && newError < oldError) {
				// 評価時と同じ勾配とステップ幅で候補を再計算し、確定する。
				visitActive([&](std::size_t index, std::size_t front, std::size_t side, std::size_t top) {
					density[index] = candidateDensity(index, front, side, top, step);
				});

				current = std::move(trial);
				progress = {
					iteration + 1, step, current.frontMse, current.sideMse, current.topMse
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
