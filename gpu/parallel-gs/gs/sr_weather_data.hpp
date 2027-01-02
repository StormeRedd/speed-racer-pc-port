// Speed Racer port: the weather of one picture, laid out as sr_weather.h reads it.
#pragma once
#include <cstddef>
#include <stdint.h>
namespace ParallelGS
{
constexpr int kCars = 12; // a race alone has twelve, a room eight; sr_weather.h has the same number
struct WeatherData
{
	struct View { float position[4], right[4], up[4], dir[4], frustum[4], port[4], speed[4]; } view[2];
	struct Car { float position[4], forward[4], up[4]; } car[kCars];
	float state[4], more[4], wind[4], cloud[4];
	uint32_t place[4], place2[4];
	float size[4];
	float hitAt[kCars][4], hitGo[kCars][4], hitWay[kCars][4]; // the last blow each car took: place and time, how the water was going and how hard, from which side
	float sun[4]; // where it stands; how much of the painted sky gives way to a real one
	float night[4]; // how dark it is, how strong the lamps of the cars are, fog, how much of the sky is a night one
	float blastAt[4][4], blastGo[4][4]; // cars that blew up: place and seconds since then, how they were going and a number
	float extra[kCars][4]; // of each car: smoke of the tyres, brakes
	float flare[kCars][4]; // the light of each car's fire: where, how strong
	struct Fire { float a[4], b[4], c[4], d[4]; } fire[32]; // the start and how wide it is, half way and how strong, the end and how much turbo; how far the gas has gone, a number, 1 on the ground, burst
	float fireUp[32][4]; // of those on the ground
	uint32_t fires[4]; // how many
	float real[4]; // the clear skin of the paint, the shade under the cars, the ground, vivid colours: 0 none, 1 all
	float strike[4]; // a lightning: where it stands, how high the clouds are over it; how bright its line is
	float strike2[4]; // a number of its own, 1: from cloud to cloud, how far down it has come, how bright its branches are
	float track[4]; // 1: the painted sky of this track is dark, with lamps before it, 2: and a black city at its edge; how much of what falls is snow; how much snow lies
	float drift[4]; // where the wind has carried the snow: x, how far it has come down, z; how hard it blows
	float road[64][4]; // the borders of the track near the camera, in pairs: left, metres along it; right, 1 when it goes on to the next pair
	uint32_t roads[4]; // how many pairs, half the width in centimetres, how much is drawn of a blow (0 to 100), how many blows there are
	float trail[kCars][4]; // where across the track each car was 8, 18, 32 and 50 m ago
	float struckAt[12][4]; // blows of metal, the newest first: where, seconds since then
	float struckGo[12][4]; // how the car was going, how hard it was
	float struckWay[12][4]; // from which side; which car, and 16 times a number of its own
	float grind[kCars][4]; // where each car rubs along a wall or another car, and how hard
	float rift[2][4]; // the fourth boost in a row, for each view: how strong it is now, seconds since it began, seconds since it ended, metres gone in it
	float riftWay[2][4]; // which way that car goes, which one it is
	float barrier[kCars][4]; // the same for each car: how strong, since the burst, since it ended, how hard the air is pressed before it
	float stage[2][4]; // for each view: how hard the air is pressed; how far into the light; how near the way back; how far the vapour has closed
	float knock[2][4]; // each boost knocks at the barrier: seconds since the last one, how hard
	float rides[2][4]; // for each view: how far the rain has come along with it; how much of its speed is still seen in the drops
	float lens[4]; // what lies on the glass of the camera: how clear the water is, how thick the snow, how many beads there are, ice at the rim
	float dome[kCars][4], domeSize[kCars][4]; // the round glass of a car in its new version: its middle and half its size, as the car sees them
	float led[kCars][4]; // a car in its new version: the colour of its lights, and how strong the one under it is
	float streak[kCars][3][4]; // the lines of light it leaves: the middle of its back now, half way and at the end; how hard it brakes, how much turbo, half of what is between the two
	float water[kCars][4]; // the drops on the paint of each car: how many have gathered, how far they have run down its sides, how far down over its top
	float space[4]; // the Grand Prix Space: 1 the belt of stones, 2 the world of ice, 3 the temple of the sun, 4 the black hole; the weather of that place; the storm of the sun; dust of stars
	float stones[4]; // how many stones fall or lie, how hard the hole pulls, whether the car floats
	float stone[24][4], stoneTo[24][4], stoneWay[24][4], stoneUp[24][4]; // where, how big; where it strikes, seconds since then; from which side it comes, a number; the way up there, 1 when it lands
	uint32_t bead[1000][4]; // those: place, half the size, how it lies and how strong, what it is and a number (only the pass that draws them gets these)
};
static_assert(offsetof(WeatherData, bead) == (kCars - 8) * 18 * 16 + 8 * 16 + 16 + 2 * 7 * 16 + 8 * 3 * 16 + 7 * 16 + 3 * 8 * 16 + 2 * 16 + 2 * 4 * 16 + 8 * 16 + 8 * 16 + 32 * 5 * 16 + 6 * 16 + 65 * 16 + 8 * 16 + 44 * 16 + 18 * 16 + 16 * 16 + 32 * 16 + 16 + 97 * 16, "the shaders read it as it is");
}
