// The shipping host library's finite dispatch, for tests (host=1). The library translation unit is
// compiled into the harness with upstream's BuildDispatchList renamed (CMakeLists.txt).
#include "sss/screen_space_shadows.h"

#include <cstring>
#include <stdexcept>

void harnessHostDispatch(const float lightProjection[4], unsigned width, unsigned height, bool owned, float lightCoordinate[4], int& count,
                         int (*groups)[3], int (*waveOffsets)[2])
{
    sss::DispatchList list;
    std::string error;
    if (!sss::buildDispatchList(lightProjection, width, height, list, error, owned))
        throw std::runtime_error(error);
    std::memcpy(lightCoordinate, list.lightCoordinate, sizeof(list.lightCoordinate));
    count = list.count;
    for (int i = 0; i < list.count; i++)
    {
        groups[i][0] = int(list.dispatch[i].groupsX);
        groups[i][1] = int(list.dispatch[i].groupsY);
        groups[i][2] = int(list.dispatch[i].groupsZ);
        waveOffsets[i][0] = list.dispatch[i].waveOffset[0];
        waveOffsets[i][1] = list.dispatch[i].waveOffset[1];
    }
}
