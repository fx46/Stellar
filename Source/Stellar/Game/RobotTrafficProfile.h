#pragma once

/** Reserved footprint includes the rendered 2.6 x 1.5 m body plus a small tolerance.
 * Junction radii remain conservative; derived routes/reservations rebuild after loading.
 */
namespace CargoRobotTraffic
{
constexpr double Length=2.8, Width=1.6;
constexpr double StandGap=1.0, StopMargin=1.75;
constexpr double MinWaitingLane=4.5;
}
