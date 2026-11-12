"""Turn an Assetto Corsa car's data folder into the driving-model spec the game reads.

python3 ac_car_spec.py <car id>     (expects Cars/_raw/<id>/<id>/data, run acd.py first if the car ships data.acd)
Writes Cars/<id>/<id>_spec.json. Every number is traceable to a line in the mod's ini/lut files.
"""
import json, math, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))) + '/Cars'


def ini(path):
    out, sec = {}, None
    if not os.path.exists(path): return out
    for line in open(path, encoding='utf-8', errors='replace'):
        line = line.split(';')[0].strip()
        if not line: continue
        m = re.match(r'\[(.+)\]', line)
        if m: sec = out.setdefault(m.group(1).strip().upper(), {}); continue
        if '=' in line and sec is not None:
            k, v = line.split('=', 1); sec.setdefault(k.strip().upper(), v.strip())
    return out


def lut(path):
    pts = []
    if not os.path.exists(path): return pts
    for line in open(path, encoding='utf-8', errors='replace'):
        line = line.split(';')[0].strip()
        if '|' in line:
            a, b = line.split('|')[:2]
            try: pts.append((float(a), float(b)))
            except ValueError: pass
    return pts


def at(pts, x):
    if not pts: return 0.0
    if x <= pts[0][0]: return pts[0][1]
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        if x <= x1: return y0 + (y1 - y0) * (x - x0) / (x1 - x0)
    return pts[-1][1]


def f(d, sec, key, default=0.0):
    try: return float(d[sec][key].split(',')[0])
    except (KeyError, ValueError): return default


def instruments(D, displays):
    """Digital dash readouts (digital_instruments.ini [ITEM_n]) the game can drive, placed at the model's DISPLAY_* nodes."""
    out = []
    dig = ini(f'{D}/digital_instruments.ini')
    for sec in sorted(dig):
        it = dig[sec]
        kind = it.get('TYPE', '').upper()
        node = it.get('PARENT', '').upper()
        if not sec.startswith('ITEM') or kind not in ('GEAR', 'SPEED', 'RPM') or node not in displays: continue
        try: col = [min(255.0, float(x)) / 255.0 for x in it.get('COLOR', '255,255,255').split('/')[0].split(',')[:3]]
        except ValueError: col = [1, 1, 1]
        try: size = float(it.get('SIZE', '0.02').split('/')[0])
        except ValueError: size = 0.02
        if size > 0.05 or 'HUD' in node: continue   # not a dash readout: oversized placeholder text, or the head-up display (its items are laid out by offsets the game does not apply)
        out.append({'type': kind, 'pos_cm': displays[node], 'size_cm': round(size * 100, 2), 'color': col})
    return out


def needles(D, car_dir, car, spec):
    """Analog gauges (analog_instruments.ini) for the needle parts car_needles.py exported.
    Angle in degrees from the exported rest pose, in the form the game applies it: FQuat(axis with Y negated, radians(angle))
    (that is the mod's own angle with the sign flipped: AC's positive = clockwise for the driver):
        (clamp(value, min, max) - rest_value) * deg_per_unit          or, with "lut": interpolate [value, deg] pairs.
    A lut gauge also carries the straight-line deg_per_unit through its end points, for a reader that ignores "lut".
    Units: RPM rpm, SPEED km/h, FUEL litres, WATER / OIL deg C, TURBO bar. "static": no data in the mod, leave at rest."""
    path = f'{car_dir}/{car}_needles.json'
    if not os.path.exists(path): return []
    geo = json.load(open(path))
    secs, sec = {}, None
    ana = f'{D}/analog_instruments.ini'
    if os.path.exists(ana):
        for line in open(ana, encoding='utf-8', errors='replace'):
            line = line.split(';')[0].strip()
            m = re.match(r'\[(.+)\]', line)
            if m: sec = secs.setdefault(m.group(1).strip().upper(), {'_lut': []}); continue
            if sec is None or not line: continue
            if '=' in line and not re.match(r'^[-\d.]+\s*[|=]', line):
                k, v = line.split('=', 1); k = k.strip().upper(); v = v.strip()
                if k == 'LUT' and v.startswith('('):
                    sec['_lut'] += [[float(a), float(b)] for a, b in (pair.split('=') for pair in v.strip('()').split('|') if '=' in pair)]
                else: sec.setdefault(k, v)
            else:
                m = re.match(r'^([-\d.]+)\s*[|=]\s*([-\d.]+)', line)
                if m: sec['_lut'].append([float(m.group(1)), float(m.group(2))])
    DEFAULT = {'RPM_INDICATOR': ('ARROW_RPM', 'RPM'), 'SPEED_INDICATOR': ('ARROW_SPEED', 'SPEED'), 'FUEL_INDICATOR': ('ARROW_FUEL', 'FUEL'),
               'TURBO_INDICATOR': ('ARROW_TURBO', 'TURBO'), 'WATER_TEMP': ('ARROW_WATER', 'WATER'), 'OIL_TEMP': ('ARROW_OIL_TEMP', 'OIL')}
    by_node = {}
    for name, it in secs.items():
        node, kind = DEFAULT.get(name, (None, None))
        node = (it.get('OBJECT_NAME') or node or '').upper()
        if node and kind: by_node[node] = (kind, it)
    num = lambda it, k, d: (float(it[k]) if it.get(k, '') not in ('',) else d) if it else d
    carini = ini(f'{D}/car.ini')
    out = []
    for n in geo['needles']:
        kind, it = by_node.get(n['node'], (None, None))
        e = {'type': kind or n['type'], 'part': n['part'], 'pos_cm': n['pos_cm'], 'axis': n['axis']}
        if it is None: e.update({'static': True, 'zero_deg': 0.0, 'deg_per_unit': 0.0, 'min': 0.0, 'max': 0.0, 'rest_value': 0.0})
        else:
            zero, step, lo = num(it, 'ZERO', 0.0), num(it, 'STEP', 0.0), num(it, 'MIN_VALUE', 0.0)
            hi = num(it, 'MAX_VALUE', {'RPM': spec.get('limiter_rpm', 8000) + 500, 'SPEED': 400.0, 'FUEL': f(carini, 'FUEL', 'MAX_FUEL', 60), 'TURBO': 3.0}.get(kind, 140.0))
            if it['_lut']:
                L = sorted(it['_lut']); lo, hi = L[0][0], L[-1][0]
                step = (L[-1][1] - L[0][1]) / max(hi - lo, 1e-6); zero += L[0][1]
                e['lut'] = [[v, -(dg + num(it, 'ZERO', 0.0))] for v, dg in L]
            e.update({'zero_deg': -zero, 'deg_per_unit': -step, 'min': lo, 'max': hi, 'rest_value': round(lo - zero / step, 3) if step else lo})
        out.append(e)
    return out


def patch_gauges(car):
    """Add / refresh only the dashboard entries ("needles", "instruments") of an existing spec file."""
    car_dir = f'{ROOT}/{car}'
    spec = json.load(open(f'{car_dir}/{car}_spec.json'))
    D = f'{ROOT}/_raw/{car}/{car}/data'
    geo = json.load(open(f'{car_dir}/{car}.json'))
    displays = geo.get('displays') or {}
    if not displays and os.path.exists(f'{car_dir}/{car}_needles.json'): displays = json.load(open(f'{car_dir}/{car}_needles.json')).get('displays', {})
    spec['needles'] = needles(D, car_dir, car, spec)
    spec['instruments'] = instruments(D, displays)
    json.dump(spec, open(f'{car_dir}/{car}_spec.json', 'w'), indent=1)
    print(car, 'needles', [(n['type'], n['part'], n.get('deg_per_unit'), 'static' if n.get('static') else '') for n in spec['needles']], 'digital', [i['type'] for i in spec['instruments']])


def patch_extras(car):
    """Add the driver's eye point (car.ini DRIVEREYES) and the exhaust flames (flames.ini) to an existing spec file.
    Assetto Corsa car space is x = left, y = up, z = forward (metres); the spec uses [forward, left, up] in cm."""
    D = f'{ROOT}/_raw/{car}/{car}/data'
    spec = json.load(open(f'{ROOT}/{car}/{car}_spec.json'))
    conv = lambda v: [round(v[2] * 100, 2), round(v[0] * 100, 2), round(v[1] * 100, 2)]
    vec = lambda t: [float(x) for x in t.split(',')[:3]]
    carini = ini(f'{D}/car.ini')
    eyes = carini.get('GRAPHICS', {}).get('DRIVEREYES')
    if eyes: spec['driver_eye_cm'] = conv(vec(eyes))
    fl = ini(f'{D}/flames.ini')
    flames = []
    for sec in sorted(k for k in fl if k.startswith('FLAME_')):
        t = fl[sec]
        if 'POSITION' not in t: continue
        d = vec(t.get('DIRECTION', '0,0,-1'))
        flames.append({'pos_cm': conv(vec(t['POSITION'])), 'dir': [round(d[2], 4), round(d[0], 4), round(d[1], 4)],
                       'width_cm': round(float(t.get('VSIZE_START', 0.12)) * 100 * float(t.get('SIZE_MULT', 1)), 1),
                       'length_cm': round(float(t.get('LSIZE', 0.3)) * 100 * float(t.get('SIZE_MULT', 1)), 1), 'group': int(float(t.get('GROUP', 0)))})
    # Several entries often sit on the same pipe (start / body / flash sprites): one flame per distinct tailpipe.
    pipes = []
    for f_ in flames:
        for p_ in pipes:
            if sum((a - b) ** 2 for a, b in zip(p_['pos_cm'], f_['pos_cm'])) < 8 ** 2:
                p_['length_cm'] = max(p_['length_cm'], f_['length_cm']); p_['width_cm'] = max(p_['width_cm'], f_['width_cm']); break
        else: pipes.append(dict(f_))
    spec['flames'] = pipes
    spec['flame_intensity'] = float(fl.get('HEADER', {}).get('INTENSITY', 10))
    json.dump(spec, open(f'{ROOT}/{car}/{car}_spec.json', 'w'), indent=1)
    print(car, 'eye', spec.get('driver_eye_cm'), 'flames', [(p_['pos_cm'], p_['length_cm']) for p_ in pipes])


def patch_engine(car):
    """Refresh only the engine curve and turbo numbers of an existing spec file (same maths as main())."""
    D = f'{ROOT}/_raw/{car}/{car}/data'
    spec = json.load(open(f'{ROOT}/{car}/{car}_spec.json'))
    eng = ini(f'{D}/engine.ini')
    turbos = [eng[s] for s in sorted(eng) if s.startswith('TURBO_')]
    def boost(rpm):
        return sum(min(float(t.get('MAX_BOOST', 0)) * min(1.0, rpm / float(t['REFERENCE_RPM'])), float(t.get('WASTEGATE', 0)) or 99.0) for t in turbos)
    limiter = f(eng, 'ENGINE_DATA', 'LIMITER', 7000)
    base = lut(f'{D}/' + eng.get('HEADER', {}).get('POWER_CURVE', 'power.lut'))
    rpms = sorted({r for r, _ in base if r <= limiter + 300} | {limiter} | {float(t['REFERENCE_RPM']) for t in turbos})
    full = [(r, at(base, r) * (1 + boost(r))) for r in rpms]
    peak = max(t for _, t in full)
    old = spec['peak_torque_nm']
    spec['peak_torque_nm'] = round(peak, 1)
    spec['torque'] = [[r, round(t / peak, 4)] for r, t in full]
    spec['offboost'] = [[r, round(at(base, r) / peak, 4)] for r in rpms]
    spec['boost_gamma'] = round(sum(float(t.get('GAMMA', 1)) for t in turbos) / max(len(turbos), 1), 3) if turbos else 1.0
    spec['boost_bar'] = round(max(boost(r) for r in rpms), 3) if turbos else 0.0
    spec['turbos'] = len(turbos)
    json.dump(spec, open(f'{ROOT}/{car}/{car}_spec.json', 'w'), indent=1)
    print(f"{car}: peak {old} -> {spec['peak_torque_nm']} Nm, {len(turbos)} turbo(s), {spec['boost_bar']} bar, gamma {spec['boost_gamma']}, spool {spec.get('turbo_spool_s')} s; torque at 2000/3000/4000 rpm: " + ' / '.join(f'{at(full, r):.0f}' for r in (2000, 3000, 4000)))


def main(car):
    D = f'{ROOT}/_raw/{car}/{car}/data'
    carini, sus, drv, eng, brk, tyr, aero = (ini(f'{D}/{n}.ini') for n in ('car', 'suspensions', 'drivetrain', 'engine', 'brakes', 'tyres', 'aero'))
    geo = json.load(open(f'{ROOT}/{car}/{car}.json'))

    # Engine: power.lut is the off-boost curve; each turbo adds boost * min(1, (rpm / REFERENCE_RPM) ^ GAMMA).
    turbos = [eng[s] for s in sorted(eng) if s.startswith('TURBO_')]
    def boost(rpm):
        # Assetto Corsa: boost = MAX_BOOST * min(1, rpm / REFERENCE_RPM) * throttle^GAMMA, capped by the wastegate
        # (0 = none). GAMMA is the throttle sensitivity, so the full-throttle curve here is linear in rpm.
        return sum(min(float(t.get('MAX_BOOST', 0)) * min(1.0, rpm / float(t['REFERENCE_RPM'])), float(t.get('WASTEGATE', 0)) or 99.0) for t in turbos)
    limiter = f(eng, 'ENGINE_DATA', 'LIMITER', 7000)
    base = lut(f'{D}/' + eng.get('HEADER', {}).get('POWER_CURVE', 'power.lut'))
    rpms = sorted({r for r, _ in base if r <= limiter + 300} | {limiter})
    full = [(r, at(base, r) * (1 + boost(r))) for r in rpms]
    peak = max(t for _, t in full)
    offboost = [(r, at(base, r)) for r in rpms]
    lag_up = sum(float(t.get('LAG_UP', 0.99)) for t in turbos) / max(len(turbos), 1)
    lag_dn = sum(float(t.get('LAG_DN', 0.99)) for t in turbos) / max(len(turbos), 1)

    gears = [f(drv, 'GEARS', f'GEAR_{i}') for i in range(1, int(f(drv, 'GEARS', 'COUNT', 6)) + 1)]
    inertia = [float(x) for x in carini['BASIC']['INERTIA'].split(',')]
    mass = f(carini, 'BASIC', 'TOTALMASS', 1500)

    def tyre(sec):
        t = tyr[sec]
        g = lambda k, d=0.0: float(t.get(k, d))
        return {'name': t.get('NAME'), 'radius_m': g('RADIUS', 0.33), 'width_m': g('WIDTH', 0.25),
                'mu_y': g('DY_REF', g('DY0', 1.3)), 'mu_x': g('DX_REF', g('DX0', 1.3)), 'fz0': g('FZ0', 4000),
                'ls_exp_y': g('LS_EXPY', 0.85), 'ls_exp_x': g('LS_EXPX', 0.9), 'peak_slip_deg': g('FRICTION_LIMIT_ANGLE', 7.5),
                'falloff': g('FALLOFF_LEVEL', 0.87), 'peak_slip_ratio': 0.09, 'rolling_n': g('ROLLING_RESISTANCE_0', 12), 'inertia': g('ANGULAR_INERTIA', 1.4)}

    body = next((aero[s] for s in sorted(aero) if s.startswith('WING') and aero[s].get('NAME', '').upper() == 'BODY'), None)
    cd = 0.33
    if body:
        cd = at(lut(f'{D}/' + body.get('LUT_AOA_CD', 'wing_body_AOA_CD.lut')), float(body.get('ANGLE', 0))) * float(body.get('CD_GAIN', 1))
        area = float(body.get('CHORD', 1)) * float(body.get('SPAN', 2))
    else: area = 2.2
    lift = 0.0
    for s in sorted(aero):
        w = aero[s]
        if s.startswith('WING') and w.get('NAME', '').upper() != 'BODY' and w.get('LUT_AOA_CL'):
            lift += at(lut(f'{D}/' + w['LUT_AOA_CL']), float(w.get('ANGLE', 0))) * float(w.get('CL_GAIN', 1)) * float(w.get('CHORD', 1)) * float(w.get('SPAN', 2))

    front_roll = f(sus, 'FRONT', 'SPRING_RATE') + f(sus, 'ARB', 'FRONT')
    rear_roll = f(sus, 'REAR', 'SPRING_RATE') + f(sus, 'ARB', 'REAR')
    spec = {
        'car': car, 'name': carini.get('INFO', {}).get('SCREEN_NAME', car),
        'mass_kg': mass, 'yaw_inertia': round(mass / 12.0 * (inertia[0] ** 2 + inertia[2] ** 2), 1),
        'wheelbase_m': f(sus, 'BASIC', 'WHEELBASE', geo['wheelbase_m']), 'front_weight': f(sus, 'BASIC', 'CG_LOCATION', 0.5),
        'track_f_m': f(sus, 'FRONT', 'TRACK', 1.6), 'track_r_m': f(sus, 'REAR', 'TRACK', 1.6),
        # suspensions.ini BASEY is the wheel centre's height relative to the CG (negative = below it): CG height = tyre radius - BASEY.
        'cg_height_m': round(max(0.25, min(0.65, float(tyr['FRONT'].get('RADIUS', 0.33)) - (f(sus, 'FRONT', 'BASEY', -0.1) + f(sus, 'REAR', 'BASEY', -0.1)) / 2)), 3),
        'front_roll_share': round(front_roll / (front_roll + rear_roll), 3),
        'spring_f': f(sus, 'FRONT', 'SPRING_RATE'), 'spring_r': f(sus, 'REAR', 'SPRING_RATE'),
        'damp_f': (f(sus, 'FRONT', 'DAMP_BUMP') + f(sus, 'FRONT', 'DAMP_REBOUND')) / 2, 'damp_r': (f(sus, 'REAR', 'DAMP_BUMP') + f(sus, 'REAR', 'DAMP_REBOUND')) / 2,
        'steer_max_rad': round(math.radians(f(carini, 'CONTROLS', 'STEER_LOCK', 450) / f(carini, 'CONTROLS', 'STEER_RATIO', 14)), 4),
        'idle_rpm': f(eng, 'ENGINE_DATA', 'MINIMUM', 900), 'limiter_rpm': limiter,
        'peak_torque_nm': round(peak, 1), 'torque': [[r, round(t / peak, 4)] for r, t in full],
        'offboost': [[r, round(t / peak, 4)] for r, t in offboost],
        'coast_torque_nm': f(eng, 'COAST_REF', 'TORQUE', 80), 'engine_inertia': f(eng, 'ENGINE_DATA', 'INERTIA', 0.2),
        'turbo_spool_s': round(1.0 / (333.0 * max(1e-4, 1 - lag_up)), 3), 'turbo_fall_s': round(1.0 / (333.0 * max(1e-4, 1 - lag_dn)), 3),
        'gears': gears, 'final_drive': f(drv, 'GEARS', 'FINAL', 3.5), 'drive': drv.get('TRACTION', {}).get('TYPE', 'RWD'),
        'shift_up_s': f(drv, 'GEARBOX', 'CHANGE_UP_TIME', 100) / 1000, 'shift_dn_s': f(drv, 'GEARBOX', 'CHANGE_DN_TIME', 150) / 1000,
        'diff_power': f(drv, 'DIFFERENTIAL', 'POWER', 0.3), 'diff_coast': f(drv, 'DIFFERENTIAL', 'COAST', 0.2), 'diff_preload_nm': f(drv, 'DIFFERENTIAL', 'PRELOAD', 20),
        'brake_torque_nm': f(brk, 'DATA', 'MAX_TORQUE', 5000), 'brake_front': f(brk, 'DATA', 'FRONT_SHARE', 0.65), 'handbrake_torque_nm': f(brk, 'DATA', 'HANDBRAKE_TORQUE', 2000),
        'tyre_f': tyre('FRONT'), 'tyre_r': tyre('REAR'),
        'drag_k': round(0.5 * 1.225 * cd * area, 4), 'lift_k': round(0.5 * 1.225 * lift, 4),
        'wheels': geo['wheels'], 'steer': geo.get('steer'), 'parts': geo.get('parts', []),
        'steer_lock_deg': f(carini, 'CONTROLS', 'STEER_LOCK', 450), 'instruments': instruments(D, geo.get('displays', {})),
    }
    spec['needles'] = needles(D, f'{ROOT}/{car}', car, spec)
    out = f'{ROOT}/{car}/{car}_spec.json'
    json.dump(spec, open(out, 'w'), indent=1)
    kw = max(t * r for r, t in full) * 2 * math.pi / 60 / 1000
    print(f"{spec['name']}: {mass:.0f} kg, {peak:.0f} Nm, {kw:.0f} kW ({kw * 1.341:.0f} hp), {len(gears)} gears, drag_k {spec['drag_k']}, front roll {spec['front_roll_share']}, mu {spec['tyre_f']['mu_y']}/{spec['tyre_r']['mu_y']} -> {out}")


if __name__ == '__main__':
    # ac_car_spec.py <car>            full spec from the mod's data
    # ac_car_spec.py --gauges <car>   only refresh the dashboard entries of an existing spec
    if sys.argv[1] == '--gauges': [patch_gauges(c) for c in sys.argv[2:]]
    elif sys.argv[1] == '--extras': [patch_extras(c) for c in sys.argv[2:]]
    elif sys.argv[1] == '--engine': [patch_engine(c) for c in sys.argv[2:]]
    else: main(sys.argv[1])
