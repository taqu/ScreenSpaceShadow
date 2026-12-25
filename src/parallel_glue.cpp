// Keeps the host API's types out of the harness translation unit.
#include "sss/screen_space_shadows.h"

#include <cstring>
#include <stdexcept>

void harnessParallelDispatch(const float lightProjection[4], unsigned width, unsigned height, float lightCoordinate[4], unsigned groups[3])
{
    sss::DispatchList list;
    std::string error;
    if (!sss::buildParallelDispatchList(lightProjection, width, height, list, error))
        throw std::runtime_error(error);
    std::memcpy(lightCoordinate, list.lightCoordinate, sizeof(list.lightCoordinate));
    groups[0] = list.dispatch[0].groupsX;
    groups[1] = list.dispatch[0].groupsY;
    groups[2] = list.dispatch[0].groupsZ;
}
