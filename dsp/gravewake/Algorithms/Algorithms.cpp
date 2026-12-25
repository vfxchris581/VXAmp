#include "Room/RoomEngine.h"
#include "Hall/HallEngine.h"
#include "Plate/PlateEngine.h"
#include "Spring/SpringEngine.h"
#include "Swell/SwellEngine.h"
#include "Bloom/BloomEngine.h"
#include "Cloud/CloudEngine.h"
#include "Chorale/ChoraleEngine.h"
#include "Shimmer/ShimmerEngine.h"
#include "Magneto/MagnetoEngine.h"
#include "Nonlinear/NonlinearEngine.h"
#include "Reflections/ReflectionsEngine.h"
namespace gw {
std::unique_ptr<Algorithm> createAlgorithm (EngineType e)
{
    switch (e)
    {
        case Room: return std::make_unique<RoomEngine>();           case Hall: return std::make_unique<HallEngine>();
        case Plate: return std::make_unique<PlateEngine>();         case Spring: return std::make_unique<SpringEngine>();
        case Swell: return std::make_unique<SwellEngine>();         case Bloom: return std::make_unique<BloomEngine>();
        case Cloud: return std::make_unique<CloudEngine>();         case Chorale: return std::make_unique<ChoraleEngine>();
        case Shimmer: return std::make_unique<ShimmerEngine>();     case Magneto: return std::make_unique<MagnetoEngine>();
        case Nonlinear: return std::make_unique<NonlinearEngine>(); default: return std::make_unique<ReflectionsEngine>();
    }
}
}
