#include "VolumeProjection.h"

#include <cmath>
#include <stdexcept>

namespace cloudvolume {
namespace {

// gridの妥当性判定
void validateGrid(const ProjectionGrid & grid) {
	if (grid.width <= 0 || grid.height <= 0 || grid.depth <= 0
		|| !std::isfinite(grid.voxelSizeX) || grid.voxelSizeX <= 0.0
		|| !std::isfinite(grid.voxelSizeY) || grid.voxelSizeY <= 0.0
		|| !std::isfinite(grid.voxelSizeZ) || grid.voxelSizeZ <= 0.0
		|| !std::isfinite(grid.extinction) || grid.extinction <= 0.0) {
		throw std::invalid_argument("Invalid volume projection grid.");
	}
}

// 密度の総和を使ってある面の不透明度を算出する
// 絵と比較して、誤差と勾配を算出する
double evaluateView(
	const std::vector<double> & sums,
	const std::vector<double> & target,
	// 減衰係数と1ボクセルの厚みの積
	double extinctionPerVoxel,
	// ProjectionEvaluationの不透明度
	std::vector<double> & alpha,
	// ProjectionEvaluationの勾配
	std::vector<double> & gradient) {

	// レイ数の逆数(のちの計算に使う)
	const double invCount = 1.0 / static_cast<double>(sums.size());
	// ProjectionEvaluationの変数のサイズをレイに合わせる
	alpha.resize(sums.size());
	gradient.resize(sums.size());

	// 各レイの二乗誤差の合計
	double squaredError = 0.0;
	for (std::size_t i = 0; i < sums.size(); ++i) {
		// 光学的厚さ(τ = σlΣρj)
		// extinctionPerVoxel = σlで、sums = Σρj
		const double tau = extinctionPerVoxel * sums[i];
		// 透過率(T = e^(-τ))
		const double transmittance = std::exp(-tau);
		// 不透明度(1 - e^(-τ))
		alpha[i] = -std::expm1(-tau);
		// 不透明度の目標(絵)と結果(3D)の誤差
		const double error = alpha[i] - target[i];

		squaredError += error * error;
		// 勾配
		// MSEを今回の変数(密度)で微分したもの(∂E/∂S)
		// ∂E/∂S = (∂E/∂α) × (∂α/∂S)
		// E = (1/N) × Σ(α - t)^2
		// ->    ∂E/∂α = (2/N) × (α - t)    ->     2.0 * invCount * error
		// Beer–Lambertの法則より、α = 1 - exp(-σ × l × S)
		// ->     ∂α/∂S = σ × l × exp(-σ × l × S)    ->     transmittance * extinctionPerVoxel
		gradient[i] = 2.0 * invCount * error
			* transmittance * extinctionPerVoxel;
	}

	// 返り値は投影全体のMSE(平均二乗誤差)
	return squaredError * invCount;
}

} // namespace

// 与えられた密度場(density)を走査し、各投影面の各レイにおける密度の総和を求める
// evaluateView() に渡す sums を生成し、ボクセルの密度を入れていく
ProjectionImages sumDensityAlongRays(
	const ProjectionGrid & grid, const std::vector<float> & density) {

	validateGrid(grid);
	// あるzに対応するXY平面一枚分のボクセル数
	const std::size_t sliceSize = static_cast<std::size_t>(grid.width) * grid.height;
	if (density.size() != sliceSize * grid.depth) {
		throw std::invalid_argument("Invalid density array size.");
	}

	ProjectionImages sums;
	sums.front.assign(sliceSize, 0.0);
	sums.side.assign(static_cast<std::size_t>(grid.depth) * grid.height, 0.0);
	sums.top.assign(static_cast<std::size_t>(grid.width) * grid.depth, 0.0);

	for (int z = 0; z < grid.depth; ++z) {
		const std::size_t sliceOffset = static_cast<std::size_t>(z) * sliceSize;

		for (int y = 0; y < grid.height; ++y) {
			const std::size_t frontRow = grid.frontIndex(0, y);
			double sideSum = 0.0;

			for (int x = 0; x < grid.width; ++x) {
				const std::size_t frontPixel = frontRow + x;
				const double value = density[sliceOffset + frontPixel];
				sums.front[frontPixel] += value;
				sideSum += value;
				sums.top[grid.topIndex(x, z)] += value;
			}

			sums.side[grid.sideIndex(z, y)] = sideSum;
		}
	}

	return sums;
}

// evaluateView()を三面に実行し、結果をresultという変数にして返す
ProjectionEvaluation evaluateProjection(
	const ProjectionGrid & grid,
	const ProjectionImages & raySums,
	const ProjectionImages & targetAlpha) {

	validateGrid(grid);
	// 各面のレイの総数
	const std::size_t frontCount = static_cast<std::size_t>(grid.width) * grid.height;
	const std::size_t sideCount = static_cast<std::size_t>(grid.depth) * grid.height;
	const std::size_t topCount = static_cast<std::size_t>(grid.width) * grid.depth;

	if (raySums.front.size() != frontCount || targetAlpha.front.size() != frontCount
		|| raySums.side.size() != sideCount || targetAlpha.side.size() != sideCount
		|| raySums.top.size() != topCount || targetAlpha.top.size() != topCount) {
		throw std::invalid_argument("Invalid projection image size.");
	}

	ProjectionEvaluation result;
	result.frontMse = evaluateView(
		raySums.front, targetAlpha.front, grid.extinction * grid.voxelSizeZ,
		result.alpha.front, result.gradientByRaySum.front);
	result.sideMse = evaluateView(
		raySums.side, targetAlpha.side, grid.extinction * grid.voxelSizeX,
		result.alpha.side, result.gradientByRaySum.side);
	result.topMse = evaluateView(
		raySums.top, targetAlpha.top, grid.extinction * grid.voxelSizeY,
		result.alpha.top, result.gradientByRaySum.top);
	return result;
}


// 三面の勾配を足し合わせてボクセルの密度に関する勾配を求める
double voxelGradient(
	const ProjectionGrid & grid,
	const ProjectionEvaluation & evaluation, int x, int y, int z) {

	return evaluation.gradientByRaySum.front[grid.frontIndex(x, y)]
		+ evaluation.gradientByRaySum.side[grid.sideIndex(z, y)]
		+ evaluation.gradientByRaySum.top[grid.topIndex(x, z)];
}

} // namespace cloudvolume
