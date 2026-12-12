#pragma once

#include <cstddef>
#include <vector>

namespace cloudvolume {

struct ProjectionGrid {
	int width;
	int height;
	int depth;
	double voxelSizeX;
	double voxelSizeZ;
	double extinction;

	std::size_t frontIndex(int x, int y) const {
		return static_cast<std::size_t>(y) * width + x;
	}

	std::size_t sideIndex(int z, int y) const {
		return static_cast<std::size_t>(y) * depth + z;
	}
};

struct ProjectionImages {
	std::vector<double> front; // +Zの投影。添字は [y][x]
	std::vector<double> side; // +Xの投影。添字は [y][z]
};

struct ProjectionEvaluation {
	ProjectionImages alpha;
	ProjectionImages gradientByRaySum;
	double frontMse = 0.0;
	double sideMse = 0.0;

	double totalMse() const { return frontMse + sideMse; }
};

ProjectionImages sumDensityAlongRays(
	const ProjectionGrid & grid, const std::vector<float> & density);

ProjectionEvaluation evaluateProjection(
	const ProjectionGrid & grid,
	const ProjectionImages & raySums,
	const ProjectionImages & targetAlpha);

double voxelGradient(
	const ProjectionGrid & grid,
	const ProjectionEvaluation & evaluation, int x, int y, int z);

} // namespace cloudvolume
