// The town neither rises nor ends: it is lost in the haze, ahead of the car and behind it.
// Pieces closer than HAZY are solid. A second model, that lets the sky through, draws the ones
// beyond it, so that only those few are blended.
const float HAZY = 290.0;
bool mine(float x) { return (abs(x) < HAZY) == (beyond < 0.5); }
float mist(float x) { return smoothstep(384.0, 312.0, abs(x)); }
// 0, 1, -1, 2, -2...: from the car outwards, so that what is near covers what is not.
float outwards(int i) { return float((i & 1) == 1 ? (i + 1) / 2 : -(i / 2)); }
