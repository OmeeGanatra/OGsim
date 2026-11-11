import * as THREE from 'three';

/** Ring buffer of dark quads laid on the road where rear tyres slide. */
export class Skids {
  constructor(scene, cap = 3000) {
    this.cap = cap; this.i = 0;
    this.pos = new Float32Array(cap * 18);
    this.geo = new THREE.BufferGeometry();
    this.geo.setAttribute('position', new THREE.BufferAttribute(this.pos, 3));
    this.mesh = new THREE.Mesh(this.geo, new THREE.MeshBasicMaterial({
      color: 0x050505, transparent: true, opacity: 0.42, depthWrite: false,
      polygonOffset: true, polygonOffsetFactor: -3, polygonOffsetUnits: -3,
    }));
    this.mesh.frustumCulled = false;
    scene.add(this.mesh);
  }

  /** a0/a1: previous left/right edge, b0/b1: current. */
  quad(a0, a1, b0, b1) {
    this.pos.set([a0.x, a0.y, a0.z, a1.x, a1.y, a1.z, b0.x, b0.y, b0.z, a1.x, a1.y, a1.z, b1.x, b1.y, b1.z, b0.x, b0.y, b0.z], this.i * 18);
    this.i = (this.i + 1) % this.cap;
    this.geo.attributes.position.needsUpdate = true;
  }
}

/** Soft point-sprite tyre smoke and grass dust. */
export class Smoke {
  constructor(scene, cap = 320) {
    this.cap = cap; this.i = 0;
    this.pos = new Float32Array(cap * 3); this.vel = new Float32Array(cap * 3);
    this.life = new Float32Array(cap); this.max = new Float32Array(cap);
    this.misc = new Float32Array(cap * 2); // size, alpha
    this.col = new Float32Array(cap * 3);
    const geo = new THREE.BufferGeometry();
    geo.setAttribute('position', new THREE.BufferAttribute(this.pos, 3));
    geo.setAttribute('aMisc', new THREE.BufferAttribute(this.misc, 2));
    geo.setAttribute('aCol', new THREE.BufferAttribute(this.col, 3));
    this.geo = geo;
    this.mat = new THREE.ShaderMaterial({
      transparent: true, depthWrite: false, uniforms: { uScale: { value: 600 } },
      vertexShader: `attribute vec2 aMisc; attribute vec3 aCol; varying float vA; varying vec3 vC; uniform float uScale;
        void main(){ vec4 mv = modelViewMatrix * vec4(position,1.0); gl_Position = projectionMatrix * mv; gl_PointSize = aMisc.x * uScale / max(0.1,-mv.z); vA = aMisc.y; vC = aCol; }`,
      fragmentShader: `varying float vA; varying vec3 vC;
        void main(){ float d = length(gl_PointCoord - 0.5) * 2.0; float a = smoothstep(1.0, 0.1, d) * vA; if (a < 0.004) discard; gl_FragColor = vec4(vC, a); }`,
    });
    this.points = new THREE.Points(geo, this.mat);
    this.points.frustumCulled = false;
    scene.add(this.points);
  }

  emit(x, y, z, vx, vy, vz, life, r, g, b) {
    const i = this.i; this.i = (i + 1) % this.cap;
    this.pos.set([x, y, z], i * 3); this.vel.set([vx, vy, vz], i * 3);
    this.life[i] = this.max[i] = life; this.col.set([r, g, b], i * 3);
  }

  update(dt) {
    for (let i = 0; i < this.cap; i++) {
      if (this.life[i] <= 0) { this.misc[i * 2 + 1] = 0; continue; }
      this.life[i] -= dt;
      const t = 1 - this.life[i] / this.max[i];
      for (let k = 0; k < 3; k++) this.pos[i * 3 + k] += this.vel[i * 3 + k] * dt;
      this.vel[i * 3] *= 0.97; this.vel[i * 3 + 2] *= 0.97;
      this.misc[i * 2] = 1.2 + t * 4.5;
      this.misc[i * 2 + 1] = 0.34 * (1 - t) * Math.min(1, t * 8);
    }
    this.geo.attributes.position.needsUpdate = true;
    this.geo.attributes.aMisc.needsUpdate = true;
    this.geo.attributes.aCol.needsUpdate = true;
  }
}
