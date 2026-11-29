"""Genera un modello STEP (AP214) a forma di parallelepipedo.

Serve come **segnaposto dimensionale** per i componenti di cui il costruttore non
pubblica un modello 3D e la libreria KiCad non ne fornisce uno (vedi la regola sui
modelli 3D nel README). Non e' il modello reale: riproduce solo l'ingombro esterno
preso dal datasheet, che e' quanto serve per il controllo meccanico e per il contenitore.

Uso:
    python tools/make_box_step.py OUT.step NOME X0 Y0 Z0 X1 Y1 Z1

Le coordinate sono in mm nel sistema del modello 3D di KiCad (X a destra, Y in alto,
Z verso l'alto), cioe' con la Y invertita rispetto alle coordinate del footprint.
"""
import datetime
import os
import sys


def box_step(nome, x0, y0, z0, x1, y1, z1):
    e = []          # entita': testo senza "#n = "
    def add(txt):
        e.append(txt)
        return len(e)   # gli id partono da 1

    ctx = add("APPLICATION_CONTEXT('automotive design')")
    add("APPLICATION_PROTOCOL_DEFINITION('draft international standard','automotive_design',1998,#%d)" % ctx)
    pdc = add("PRODUCT_DEFINITION_CONTEXT('part definition',#%d,'design')" % ctx)
    pctx = add("PRODUCT_CONTEXT('',#%d,'mechanical')" % ctx)
    prod = add("PRODUCT('%s','%s','',(#%d))" % (nome, nome, pctx))
    pdf = add("PRODUCT_DEFINITION_FORMATION('','',#%d)" % prod)
    pd = add("PRODUCT_DEFINITION('design','',#%d,#%d)" % (pdf, pdc))
    pds = add("PRODUCT_DEFINITION_SHAPE('','',#%d)" % pd)

    # unita' e contesto geometrico
    lu = add("( LENGTH_UNIT() NAMED_UNIT(*) SI_UNIT(.MILLI.,.METRE.) )")
    pa = add("( NAMED_UNIT(*) PLANE_ANGLE_UNIT() SI_UNIT($,.RADIAN.) )")
    sa = add("( NAMED_UNIT(*) SOLID_ANGLE_UNIT() SI_UNIT($,.STERADIAN.) )")
    unc = add("UNCERTAINTY_MEASURE_WITH_UNIT(LENGTH_MEASURE(1.E-07),#%d,"
              "'distance_accuracy_value','confusion accuracy')" % lu)
    gctx = add("( GEOMETRIC_REPRESENTATION_CONTEXT(3) GLOBAL_UNCERTAINTY_ASSIGNED_CONTEXT((#%d)) "
               "GLOBAL_UNIT_ASSIGNED_CONTEXT((#%d,#%d,#%d)) REPRESENTATION_CONTEXT('','3D') )"
               % (unc, lu, pa, sa))

    def point(x, y, z):
        return add("CARTESIAN_POINT('',(%.6f,%.6f,%.6f))" % (x, y, z))

    def direction(x, y, z):
        return add("DIRECTION('',(%.6f,%.6f,%.6f))" % (x, y, z))

    def placement(p, zd, xd):
        return add("AXIS2_PLACEMENT_3D('',#%d,#%d,#%d)" % (p, zd, xd))

    org = point(0.0, 0.0, 0.0)
    dz = direction(0.0, 0.0, 1.0)
    dx = direction(1.0, 0.0, 0.0)
    root = placement(org, dz, dx)

    # 8 vertici, indicizzati (ix, iy, iz)
    xs, ys, zs = (x0, x1), (y0, y1), (z0, z1)
    vtx = {}
    for ix in (0, 1):
        for iy in (0, 1):
            for iz in (0, 1):
                p = point(xs[ix], ys[iy], zs[iz])
                vtx[(ix, iy, iz)] = add("VERTEX_POINT('',#%d)" % p)

    # 12 spigoli come EDGE_CURVE su rette
    edges = {}
    def edge(a, b):
        pa_ = [xs[a[0]], ys[a[1]], zs[a[2]]]
        pb_ = [xs[b[0]], ys[b[1]], zs[b[2]]]
        d = [pb_[i] - pa_[i] for i in range(3)]
        ln = max((sum(v * v for v in d)) ** 0.5, 1e-9)
        p0 = point(*pa_)
        dd = direction(*[v / ln for v in d])
        vec = add("VECTOR('',#%d,%.6f)" % (dd, ln))
        line = add("LINE('',#%d,#%d)" % (p0, vec))
        ec = add("EDGE_CURVE('',#%d,#%d,#%d,.T.)" % (vtx[a], vtx[b], line))
        edges[(a, b)] = ec
        return ec

    V = lambda ix, iy, iz: (ix, iy, iz)
    e0 = edge(V(0, 0, 0), V(1, 0, 0))
    e1 = edge(V(1, 0, 0), V(1, 1, 0))
    e2 = edge(V(1, 1, 0), V(0, 1, 0))
    e3 = edge(V(0, 1, 0), V(0, 0, 0))
    e4 = edge(V(0, 0, 1), V(1, 0, 1))
    e5 = edge(V(1, 0, 1), V(1, 1, 1))
    e6 = edge(V(1, 1, 1), V(0, 1, 1))
    e7 = edge(V(0, 1, 1), V(0, 0, 1))
    e8 = edge(V(0, 0, 0), V(0, 0, 1))
    e9 = edge(V(1, 0, 0), V(1, 0, 1))
    e10 = edge(V(1, 1, 0), V(1, 1, 1))
    e11 = edge(V(0, 1, 0), V(0, 1, 1))

    facce = [
        # (punto sul piano, normale, dir X del piano, [(edge, verso), ...])
        ((x0, y0, z0), (0, 0, -1), (1, 0, 0), [(e3, 'F'), (e2, 'F'), (e1, 'F'), (e0, 'F')]),
        ((x0, y0, z1), (0, 0, 1), (1, 0, 0), [(e4, 'T'), (e5, 'T'), (e6, 'T'), (e7, 'T')]),
        ((x0, y0, z0), (0, -1, 0), (1, 0, 0), [(e0, 'T'), (e9, 'T'), (e4, 'F'), (e8, 'F')]),
        ((x1, y0, z0), (1, 0, 0), (0, 1, 0), [(e1, 'T'), (e10, 'T'), (e5, 'F'), (e9, 'F')]),
        ((x0, y1, z0), (0, 1, 0), (-1, 0, 0), [(e2, 'T'), (e11, 'T'), (e6, 'F'), (e10, 'F')]),
        ((x0, y0, z0), (-1, 0, 0), (0, -1, 0), [(e3, 'T'), (e8, 'T'), (e7, 'F'), (e11, 'F')]),
    ]
    af = []
    for pt, nrm, xdir, loop in facce:
        oe = [add("ORIENTED_EDGE('',*,*,#%d,.%s.)" % (ec, s)) for ec, s in loop]
        el = add("EDGE_LOOP('',(%s))" % ",".join("#%d" % i for i in oe))
        fb = add("FACE_OUTER_BOUND('',#%d,.T.)" % el)
        pp = point(*pt)
        pn = direction(*nrm)
        px = direction(*xdir)
        pl = add("PLANE('',#%d)" % placement(pp, pn, px))
        af.append(add("ADVANCED_FACE('',(#%d),#%d,.T.)" % (fb, pl)))

    shell = add("CLOSED_SHELL('',(%s))" % ",".join("#%d" % i for i in af))
    brep = add("MANIFOLD_SOLID_BREP('%s',#%d)" % (nome, shell))
    rep = add("ADVANCED_BREP_SHAPE_REPRESENTATION('%s',(#%d,#%d),#%d)" % (nome, root, brep, gctx))
    add("SHAPE_DEFINITION_REPRESENTATION(#%d,#%d)" % (pds, rep))

    ts = datetime.datetime.now().strftime("%Y-%m-%dT%H:%M:%S")
    testa = ("ISO-10303-21;\nHEADER;\nFILE_DESCRIPTION(('ingombro segnaposto, non il modello del "
             "costruttore'),'2;1');\nFILE_NAME('%s','%s',('WaterControl-PCB'),('tools/make_box_step.py'),"
             "'','','');\nFILE_SCHEMA(('AUTOMOTIVE_DESIGN { 1 0 10303 214 1 1 1 1 }'));\nENDSEC;\nDATA;\n"
             % (nome, ts))
    corpo = "".join("#%d = %s;\n" % (i + 1, s) for i, s in enumerate(e))
    return testa + corpo + "ENDSEC;\nEND-ISO-10303-21;\n"


def main():
    if len(sys.argv) != 9:
        print(__doc__)
        return 2
    out, nome = sys.argv[1], sys.argv[2]
    x0, y0, z0, x1, y1, z1 = (float(v) for v in sys.argv[3:9])
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    open(out, "w", encoding="utf8").write(box_step(nome, x0, y0, z0, x1, y1, z1))
    print("scritto %s  (%.2f x %.2f x %.2f mm)" % (out, x1 - x0, y1 - y0, z1 - z0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
