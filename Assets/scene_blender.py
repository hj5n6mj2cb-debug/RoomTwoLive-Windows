import bpy,bmesh,math,random,sys
from mathutils import Vector
a=sys.argv[-1].split(":"); what=a[0]; strip=int(a[1]) if len(a)>1 else -1; random.seed(5)
bpy.ops.wm.read_factory_settings(use_empty=True); S=bpy.context.scene
def P(x,y,z): return Vector((-x,y,z))   # plugin coords: x right, y away from far wall
def mat(name,col,rough=0.5,metal=0,emit=0,grain=None,bump=0,coat=0):
    m=bpy.data.materials.new(name); m.use_nodes=True; nt=m.node_tree; b=nt.nodes['Principled BSDF']
    lin=[(c/255)**2.2 for c in col]+[1]
    b.inputs['Base Color'].default_value=lin; b.inputs['Roughness'].default_value=rough; b.inputs['Metallic'].default_value=metal
    b.inputs['Coat Weight'].default_value=coat
    if emit: b.inputs['Emission Color'].default_value=lin; b.inputs['Emission Strength'].default_value=emit
    if grain or bump:
        tc=nt.nodes.new('ShaderNodeTexCoord'); mp=nt.nodes.new('ShaderNodeMapping'); n=nt.nodes.new('ShaderNodeTexNoise')
        nt.links.new(tc.outputs['UV' if grain=='uv' else 'Object'],mp.inputs[0]); nt.links.new(mp.outputs[0],n.inputs['Vector'])
        mp.inputs['Scale'].default_value=(2,40,2) if grain=='uv' else (30,30,1.5) if grain else (60,60,60)
        n.inputs['Scale'].default_value=1; n.inputs['Detail'].default_value=6
        if grain:
            r=nt.nodes.new('ShaderNodeValToRGB'); nt.links.new(n.outputs['Fac'],r.inputs[0])
            r.color_ramp.elements[0].position=0.35; r.color_ramp.elements[1].position=0.68
            r.color_ramp.elements[0].color=[c*0.6 for c in lin[:3]]+[1]; r.color_ramp.elements[1].color=[min(1,c*1.25) for c in lin[:3]]+[1]
            nt.links.new(r.outputs[0],b.inputs['Base Color'])
        if bump:
            bp=nt.nodes.new('ShaderNodeBump'); bp.inputs['Strength'].default_value=bump; bp.inputs['Distance'].default_value=0.01
            nt.links.new(n.outputs['Fac'],bp.inputs['Height']); nt.links.new(bp.outputs[0],b.inputs['Normal'])
    return m
def obj(verts,faces,m,uv=None,bev=0):
    me=bpy.data.meshes.new('m'); me.from_pydata(verts,[],faces); me.materials.append(m)
    if uv:
        l=me.uv_layers.new()
        for i,d in enumerate(l.data): d.uv=uv[i]
    o=bpy.data.objects.new('o',me); S.collection.objects.link(o)
    if bev:
        md=o.modifiers.new('b','BEVEL'); md.width=bev; md.segments=2
    return o
def box(x,y,z,w,d,h,m,bev=0.01):
    v=[P(x+i*w,y+j*d,z+k*h) for k in (0,1) for j in (0,1) for i in (0,1)]
    f=[(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)]
    return obj(v,f,m,bev=bev)
def rod(a,b,r,m,n=16):
    a,b=P(*a),P(*b); d=b-a
    bm=bmesh.new(); bmesh.ops.create_cone(bm,cap_ends=True,segments=n,radius1=r,radius2=r,depth=d.length)
    me=bpy.data.meshes.new('c'); bm.to_mesh(me); bm.free(); me.materials.append(m)
    o=bpy.data.objects.new('c',me); S.collection.objects.link(o)
    o.location=(a+b)/2; o.rotation_mode='QUATERNION'; o.rotation_quaternion=d.to_track_quat('Z','Y'); return o
def prism(pts,z,h,m,bev=0.02):
    n=len(pts); v=[P(x,y,z) for x,y in pts]+[P(x,y,z+h) for x,y in pts]
    f=[tuple(range(n)),tuple(range(n,2*n))]+[(i,(i+1)%n,(i+1)%n+n,i+n) for i in range(n)]
    return obj(v,f,m,bev=bev)
chrome=mat('chrome',(200,200,205),0.18,1); black=mat('blk',(18,18,19),0.35); gloss=mat('gl',(5,5,6),0.18,coat=0.3)
brass=mat('br',(205,165,80),0.28,1); skin=mat('head',(232,228,218),0.55); red=mat('red',(120,14,16),0.12,0.3,coat=1)
def tripod(x,y,top):
    for a in (90,210,330):
        rod((x,y,0.28),(x+0.36*math.cos(math.radians(a)),y+0.36*math.sin(math.radians(a)),0.015),0.014,black)
    rod((x,y,0.2),(x,y,top),0.014,black)
def drum(x,y,z,r,h,front=False):
    a,b=((x,y,z),(x,y+h,z)) if front else ((x,y,z),(x,y,z+h))
    rod(a,b,r,red,40)
    A,B=Vector(a),Vector(b); d=(B-A).normalized()
    for p in (A,B): rod(tuple(p-d*0.015),tuple(p+d*0.015),r*1.04,chrome,40)
    rod(tuple(B+d*0.012),tuple(B+d*0.022),r*0.95,skin,40)
def drums():
    y=3.0
    drum(0,y-0.15,0.48,0.45,0.5,True)
    for sx in (-0.3,0.3): drum(sx,y,0.98,0.21,0.28)
    drum(-0.72,y+0.35,0.55,0.27,0.18); drum(0.78,y+0.35,0.25,0.31,0.45)
    for sx,sy in ((-0.72,y+0.35),(0.78,y+0.35)):
        for k in (-0.2,0.2): rod((sx+k,sy,0),(sx+k*0.8,sy,0.55),0.012,chrome)
    for cx,cy,cz,r in ((-0.95,y-0.1,1.38,0.33),(0.95,y-0.1,1.45,0.37),(-1.3,y+0.3,0.98,0.24)):
        tripod(cx,cy,cz); rod((cx,cy,cz),(cx,cy,cz+0.012),r,brass,48); rod((cx,cy,cz),(cx,cy,cz+0.05),0.06,brass)
def singer():
    cloth=mat('cl',(50,62,72),0.9,bump=0.4)
    for s in (-0.13,0.13): rod((s,3,0),(s*0.8,3,0.85),0.085,black)
    rod((0,3,0.82),(0,3,1.48),0.21,cloth,24); rod((0,3,1.48),(0,3,1.58),0.06,mat('sk',(190,135,105),0.6))
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.14,location=P(0,3,1.7)); bpy.context.object.data.materials.append(mat('sk2',(190,135,105),0.6))
    for s in (-0.27,0.27): rod((s*0.8,3,1.4),(s,3,0.8),0.055,cloth)
    tripod(0,3.4,1.5); rod((0,3.4,1.5),(0,3.2,1.66),0.03,chrome)
def pa():
    wood=mat('pw',(120,75,40),0.35,grain=True,coat=0.4); cloth=mat('gr',(30,28,26),0.95,bump=1)
    box(-0.6,0.02,2.0,1.2,0.5,1.5,wood,0.05); box(-0.5,0.52,2.1,1.0,0.02,1.3,cloth)
    for z,r in ((2.5,0.33),(3.08,0.19)):
        rod((0,0.54,z),(0,0.56,z),r,black,40); rod((0,0.56,z),(0,0.575,z),r*0.3,chrome,32)
def room():
    wall=mat('wall',(232,224,208),0.85,bump=0.25); oak=mat('oak',(165,100,52),0.42,grain=True)
    fab=mat('fab',(222,216,203),0.95,bump=1); ceil=mat('ceil',(28,25,23),0.8,bump=0.6); steel=mat('st',(75,66,58),0.4,0.8)
    W,H,N=5.8,5.5,17
    planks=[mat('p%d'%i,c,0.22+i%3*0.04,grain='uv',coat=0.3) for i,c in enumerate([(160,101,56),(176,116,66),(145,88,48),(188,130,78),(166,104,58),(138,84,46)])]
    box(-W,0,-0.1,2*W,N,0.098,mat('gap',(60,38,22),0.7))
    w,n5=0.108,5; k=0.7071; groups=[([],[],[]) for _ in planks]; cells=[]
    for i in range(-130,200):
        for j in range(-20,21):
            cells.append((i+2*n5*j,i,n5,1)); cells.append((i,i+1+2*n5*j,1,n5))
    for x,y,du,dv in cells:
        c=[(x*w+.002,y*w+.002),((x+du)*w-.002,y*w+.002),((x+du)*w-.002,(y+dv)*w-.002),(x*w+.002,(y+dv)*w-.002)]
        q=[((a-b)*k,(a+b)*k+8) for a,b in c]
        mx=sum(p[0] for p in q)/4; my=sum(p[1] for p in q)/4
        if abs(mx)>W or my<0 or my>13: continue
        g=groups[random.randrange(6)]; n=len(g[0]); o=random.random()*9
        g[0].extend(P(a,b,0) for a,b in q); g[1].append((n,n+1,n+2,n+3))
        uvs=[(0,0),(1,0),(1,0.2),(0,0.2)] if du>dv else [(0,0),(0,0.2),(1,0.2),(1,0)]
        g[2].extend((a+o,b+o) for a,b in uvs)
    for m,g in zip(planks,groups): obj(g[0],g[1],m,g[2])
    box(-W,-0.2,0,2*W,0.2,H,wall); box(-W-0.2,0,0,0.2,N,H,wall); box(W,0,0,0.2,N,H,wall)
    box(-W,0,H,2*W,N,0.2,ceil)
    for y in range(1,16,2): box(-W,y,H-0.09,2*W,0.09,0.09,steel)
    for x in (-3.1,3.1): box(x-0.07,0,H-0.2,0.14,N,0.14,steel)
    def slats(x0,y0,z0,wid,h,axis,side=1):
        n=int(wid/0.075)
        for i in range(n):
            if axis=='x': box(x0+i*0.075,y0,z0,0.055,0.06,h,oak,0.008)
            else: box(x0-(0.06 if side>0 else 0),y0+i*0.075,z0,0.06,0.055,h,oak,0.008)
    for x in (-2.9,-1.25,0.3,1.95): slats(x,0,0.05,0.95,2.9,'x')
    for y in (1.0,3.2,5.6,8.2,11.0):
        slats(-W+0.06,y,2.1,0.75,3.1,'y'); slats(W,y,2.1,0.75,3.1,'y')
    for x in (-4.45,3.55):   # double doors
        box(x,0,0,0.9,0.05,2.3,mat('dr',(228,222,210),0.4)); box(x+0.18,0.05,1.3,0.54,0.01,0.8,gloss)
    # clock and wall speaker
    rod((0,0.01,3.95),(0,0.09,3.95),0.36,black,48); rod((0,0.09,3.95),(0,0.1,3.95),0.31,skin,48)
    for a in range(12):
        s,c=math.sin(a*math.pi/6),math.cos(a*math.pi/6); rod((s*0.23,0.11,3.95+c*0.23),(s*0.29,0.11,3.95+c*0.29),0.008,black)
    rod((0,0.12,3.95),(-0.1,0.12,4.12),0.012,black); rod((0,0.12,3.95),(0.2,0.12,4.06),0.009,black)
    for x,y in ((-5.0,5.4),(-3.9,2.2),(3.4,1.6)):   # tall screens
        box(x,y,0.08,1.25,0.28,3.55,mat('fr',(232,226,212),0.5),0.035); box(x+0.06,y+0.28,0.14,1.13,0.02,3.43,fab)
        for a in (0.14,0.66): box(x+a,y+0.3,0.55,0.45,0.015,0.5,mat('sq',(35,35,37),0.9,bump=1))
    for i in range(7): box(4.45,3.6+i*0.42,0,1.35,0.42,2.45-i*0.3,wall,0.015)
    rod((4.45,3.6,3.35),(4.45,6.5,1.35),0.04,mat('rail',(70,35,20),0.25))
    for i in range(0,8,2): rod((4.45,3.7+i*0.4,2.3-i*0.27),(4.45,3.7+i*0.4,3.28-i*0.27),0.015,black)
    # rug
    for inset,col,z in ((0,(105,30,28),0.004),(0.14,(196,165,120),0.007),(0.22,(40,50,68),0.010),(0.55,(120,40,34),0.013),(0.66,(48,46,60),0.016)):
        box(-2.35+inset,1.6+inset,0,4.7-2*inset,3.4-2*inset,z,mat('rg',col,0.98,bump=1),0.001)
    for i in range(9):
      for j in range(5):
        cx,cy=-1.4+i*0.35,2.5+j*0.4; d=0.1
        prism([(cx-d,cy),(cx,cy-d),(cx+d,cy),(cx,cy+d)],0.016,0.002,mat('mo',random.choice([(150,60,45),(180,150,110),(75,90,105)]),0.98,bump=1),0)
    # grand piano, keyboard facing the room
    body=[(2.35,5.6),(3.95,5.6),(3.95,4.2),(3.75,3.75),(3.35,3.7),(3.05,4.1),(2.8,4.6),(2.35,4.95)]
    prism(body,0.68,0.33,gloss,0.035)
    box(2.35,5.6,0.68,1.6,0.3,0.1,gloss); box(2.45,5.62,0.78,1.4,0.24,0.035,skin,0.003)
    for i in range(36):
        if i%7 not in (2,6): box(2.47+i*0.038,5.62,0.815,0.022,0.15,0.028,black,0.002)
    for x,y in ((2.45,5.45),(3.82,5.45),(3.35,3.95)):
        rod((x,y,0.05),(x,y,0.7),0.055,gloss); rod((x,y,0),(x,y,0.07),0.045,brass)
    v=[P(x,y,1.02+(x-2.35)*0.55) for x,y in body]
    obj(v,[tuple(range(len(v)))],gloss).modifiers.new('s','SOLIDIFY').thickness=0.04
    rod((3.6,4.5,1.0),(3.5,4.5,1.64),0.012,brass)
    lamp=mat('lm',(255,215,155),0.5,emit=18); shade=mat('sh',(55,47,40),0.3,0.9)
    for x in (-3.1,3.1):
        for y in (2.2,7.5):
            rod((x,y,H-0.2),(x,y,4.85),0.015,black); rod((x,y,4.62),(x,y,4.88),0.24,shade,32); rod((x,y,4.6),(x,y,4.625),0.19,lamp,32)
def lights():
    w=bpy.data.worlds.new('w'); S.world=w; w.use_nodes=True
    bg=w.node_tree.nodes['Background']; bg.inputs[0].default_value=(0.9,0.85,0.8,1); bg.inputs[1].default_value=0.5
    def area(p,e,size,tgt,col=(1,0.86,0.68)):
        l=bpy.data.lights.new('a','AREA'); l.energy=e; l.size=size; l.color=col
        o=bpy.data.objects.new('a',l); S.collection.objects.link(o); o.location=P(*p)
        o.rotation_mode='QUATERNION'; o.rotation_quaternion=(P(*tgt)-P(*p)).to_track_quat('-Z','Y')
    for x in (-3.1,3.1):
        for y in (2.2,7.5): area((x,y,4.5),75,0.4,(x*1.25,y-0.5,0))
    area((0,6,5.1),170,3,(0,5,0),(1,0.93,0.84)); area((0,14,4),160,4,(0,3,1),(1,0.95,0.9))
def camera(loc,tgt_shift,lens,w,h):
    c=bpy.data.cameras.new('c'); c.lens=lens; c.sensor_width=36; c.sensor_fit='HORIZONTAL'; c.shift_y=tgt_shift
    o=bpy.data.objects.new('c',c); S.collection.objects.link(o); o.location=loc
    o.rotation_euler=(math.pi/2,0,math.pi); S.camera=o; S.render.resolution_x=w; S.render.resolution_y=h
S.render.engine='CYCLES'; C=S.cycles; C.use_denoising=True; C.max_bounces=5; C.use_adaptive_sampling=True
S.view_settings.view_transform='AgX'; S.view_settings.look='AgX - Medium High Contrast'; S.view_settings.exposure=0.25
lights(); main=lambda: camera(P(0,17,3),-43/1200,36*816/1200,1600,640)
if what=='room': room(); main(); C.samples=32; S.render.image_settings.file_format='JPEG'; S.render.image_settings.quality=92
else:
    S.render.film_transparent=True; C.samples=32; S.render.image_settings.color_mode='RGBA'
    if what in ('drums','singer','pa'):
        {'drums':drums,'singer':singer,'pa':pa}[what](); main()
        if what!='pa':
            fl=box(-5,0,-0.02,10,9,0.02,mat('f',(150,100,60),0.6),0); fl.is_shadow_catcher=True
    elif what=='mic':   # condenser in shock mount, centred on the capsule
        rod((0,0,-0.12),(0,0,0.11),0.045,mat('mb',(150,150,155),0.3,1),32); rod((0,0,0.11),(0,0,0.2),0.048,chrome,32)
        for z in (0.115,0.14,0.165,0.19): rod((0,0,z),(0,0,z+0.006),0.051,black,32)
        for z in (-0.08,0.06):
            bpy.ops.mesh.primitive_torus_add(major_radius=0.085,minor_radius=0.007,location=(0,0,z)); bpy.context.object.data.materials.append(black)
        for s in (-0.085,0.085): rod((s,0,-0.08),(s,0,0.06),0.006,black)
        rod((0,0,-0.2),(0,0,-0.08),0.018,black); camera((0,3,0),0,36*3/0.5,200,200)
    else: tripod(0,0,0.34); camera(P(0,3,0.75),-0.59/1.0,36*3/1.0,240,240) if False else camera(P(0,3,0.6),-0.4,36*3/1.0,240,240)
S.render.filepath='/home/claude/r/'+what+(str(strip) if strip>=0 else '')+('.jpg' if what=='room' else '.png')
if strip>=0:
    S.render.use_border=True; S.render.use_crop_to_border=False; S.render.border_min_x=strip/2; S.render.border_max_x=(strip+1)/2; S.render.border_min_y=0; S.render.border_max_y=1
bpy.ops.render.render(write_still=True)
