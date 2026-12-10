#pragma once

#include <Eigen/Dense>
#include <cstddef>

#include "shift.hpp"

namespace qoralis::model {

class PointCloud {
 public:
  explicit PointCloud();

  std::size_t size() const noexcept;

  Eigen::Vector3f point_at(std::size_t index) const;
  

  private:
  Shift shift_;
  std::vector<Eigen::Vector3f> positions_;
  std::vector<Eigen::Vector4f> rgbas_;
  std::vector<Eigen::Vector3f> normals_;
};

}  // namespace qoralis::model
