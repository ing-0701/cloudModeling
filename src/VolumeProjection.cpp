#include "VolumeProjection.h"

#include <cmath>
#include <stdexcept>

namespace cloudvolume {
namespace {

void validateGrid(const ProjectionGrid & grid) {
	if (grid.width <= 0 || grid.height <= 0 || grid.depth <= 0
		|| !std::isfinite(grid.voxelSizeX) || grid.voxelSizeX <= 0.0
		|| !std::isfinite(grid.voxelSizeZ) || grid.voxelSizeZ <= 0.0
		|| !std::isfinite(grid.extinction) || grid.extinction <= 0.0) {
		throw std::invalid_argument("Invalid volume projection grid.");
	}
}

double evaluateView(
	const std::vector<double> & sums,
	const std::vector<double> & target,
	double extinctionPerVoxel,
	std::vector<double> & alpha,
	std::vector<double> & gradient) {

	const double invCount = 1.0 / static_cast<double>(sums.size());
	alpha.resize(sums.size());
	gradient.resize(sums.size());

	double squaredError = 0.0;
	for (std::size_t i = 0; i < sums.size(); ++i) {
		const double tau = extinctionPerVoxel * sums[i];
		const double transmittance = std::exp(-tau);
		alpha[i] = -std::expm1(-tau);
		const double error = alpha[i] - target[i];

		squaredError += error * error;
		gradient[i] = 2.0 * invCount * error
			* transmittance * extinctionPerVoxel;
	}

	return squaredError * invCount;
}

} // namespace

ProjectionImages sumDensityAlongRays(
	const ProjectionGrid & grid, const std::vector<float> & density) {

	validateGrid(grid);
	const std::size_t sliceSize = static_cast<std::size_t>(grid.width) * grid.height;
	if (density.size() != sliceSize * grid.depth) {
		throw std::invalid_argument("Invalid density array size.");
	}

	ProjectionImages sums;
	sums.front.assign(sliceSize, 0.0);
	sums.side.assign(static_cast<std::size_t>(grid.depth) * grid.height, 0.0);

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
			}

			sums.side[grid.sideIndex(z, y)] = sideSum;
		}
	}

	return sums;
}

ProjectionEvaluation evaluateProjection(
	const ProjectionGrid & grid,
	const ProjectionImages & raySums,
	const ProjectionImages & targetAlpha) {

	validateGrid(grid);
	const std::size_t frontCount = static_cast<std::size_t>(grid.width) * grid.height;
	const std::size_t sideCount = static_cast<std::size_t>(grid.depth) * grid.height;

	if (raySums.front.size() != frontCount || targetAlpha.front.size() != frontCount
		|| raySums.side.size() != sideCount || targetAlpha.side.size() != sideCount) {
		throw std::invalid_argument("Invalid projection image size.");
	}

	ProjectionEvaluation result;
	result.frontMse = evaluateView(
		raySums.front, targetAlpha.front, grid.extinction * grid.voxelSizeZ,
		result.alpha.front, result.gradientByRaySum.front);
	result.sideMse = evaluateView(
		raySums.side, targetAlpha.side, grid.extinction * grid.voxelSizeX,
		result.alpha.side, result.gradientByRaySum.side);
	return result;
}

double voxelGradient(
	const ProjectionGrid & grid,
	const ProjectionEvaluation & evaluation, int x, int y, int z) {

	return evaluation.gradientByRaySum.front[grid.frontIndex(x, y)]
		+ evaluation.gradientByRaySum.side[grid.sideIndex(z, y)];
}

} // namespace cloudvolume
