// Vehicle specification: a high-downforce closed-cockpit prototype racer.
export const G = 9.81;

export const SPEC = {
  m: 780, // kg
  Iz: 1050, // yaw inertia
  a: 1.5, // CG -> front axle (m)
  b: 1.4, // CG -> rear axle (m)
  L: 2.9, // wheelbase
  h: 0.3, // CG height
  r: 0.33, // wheel radius
  mu: 1.75, // peak tyre friction
  B: 14, // Pacejka stiffness
  C: 1.45, // Pacejka shape
  kDrag: 0.62, // 0.5 * rho * CdA
  kDf: 1.9, // 0.5 * rho * ClA
  dfFront: 0.42, // aero balance
  brakeMax: 36000, // N at full pedal
  bias: 0.6, // front brake bias
  steerMax: 0.38, // rad at the wheels
  idle: 4000,
  redline: 12500,
  tqMax: 400, // Nm
  ratios: [12.5, 9.6, 7.8, 6.6, 5.75, 5.15, 4.7], // gear * final drive
};

const TQ = [
  [3000, 0.6], [4000, 0.72], [6000, 0.86], [8000, 0.97], [9500, 1.0],
  [11000, 0.96], [12000, 0.9], [12500, 0.82], [13200, 0.3],
];

export function torque(rpm) {
  if (rpm <= TQ[0][0]) return TQ[0][1] * SPEC.tqMax;
  for (let i = 1; i < TQ.length; i++) {
    if (rpm <= TQ[i][0]) {
      const [r0, t0] = TQ[i - 1];
      const [r1, t1] = TQ[i];
      return (t0 + ((t1 - t0) * (rpm - r0)) / (r1 - r0)) * SPEC.tqMax;
    }
  }
  return TQ[TQ.length - 1][1] * SPEC.tqMax;
}

// Steering lock shrinks with speed so full input lands near peak front slip.
export function steerLimit(v) {
  const geff = G + (SPEC.kDf * v * v) / SPEC.m;
  return Math.min(SPEC.steerMax, ((SPEC.L * SPEC.mu * geff) / Math.max(v * v, 9)) * 1.1 + 0.12);
}
