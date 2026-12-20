#pragma once

#include <cstddef>
#include <vector>

namespace cloudvolume {

// ボリュームの個数、ボクセルの幅、減衰係数
struct ProjectionGrid {
	int width;
	int height;
	int depth;
	double voxelSizeX;
	double voxelSizeY;
	double voxelSizeZ;
	double extinction;

	std::size_t frontIndex(int x, int y) const {
		return static_cast<std::size_t>(y) * width + x;
	}

	std::size_t sideIndex(int z, int y) const {
		return static_cast<std::size_t>(y) * depth + z;
	}

	std::size_t topIndex(int x, int z) const {
		return static_cast<std::size_t>(z) * width + x;
	}
};

// 各投影面に対応する二次元的な数値配列
struct ProjectionImages {
	std::vector<double> front; // +Zの投影。添字は [y][x]
	std::vector<double> side; // +Xの投影。添字は [y][z]
	std::vector<double> top; // +Yの投影。添字は [z][x]
};

// 投影によって得られた不透明度、誤差、勾配
struct ProjectionEvaluation {
	ProjectionImages alpha;
	ProjectionImages gradientByRaySum;
	double frontMse = 0.0;
	double sideMse = 0.0;
	double topMse = 0.0;

	double totalMse() const { return frontMse + sideMse + topMse; }
};

// 与えられた密度場(density)を走査し、各投影面の各レイにおける密度の総和を求める
// evaluateView() に渡す sums を生成する
ProjectionImages sumDensityAlongRays(
	const ProjectionGrid & grid, const std::vector<float> & density);

// evaluateView()を三面に実行し、結果をresultという変数にして返す
ProjectionEvaluation evaluateProjection(
	const ProjectionGrid & grid,
	const ProjectionImages & raySums,
	const ProjectionImages & targetAlpha);

// 三面の勾配を足し合わせてボクセルの密度に関する勾配を求める
double voxelGradient(
	const ProjectionGrid & grid,
	const ProjectionEvaluation & evaluation, int x, int y, int z);

} // namespace cloudvolume
