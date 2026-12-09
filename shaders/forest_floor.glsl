// Habitat boundaries mirror trainingForest() and forestFloorCover() on the CPU.
float trainingWoodland(vec2 p) {
    float warp=terrVNoise(p*.009+vec2(31,-17))-.5;
    float patch=terrVNoise(p*.0035+vec2(19,-7)+warp*vec2(.35,.25));
    float edge=terrVNoise(p*.018+vec2(5,23))-.5;
    float density=.92*smoothstep(.47,.62,patch+edge*.15);
    vec2 pond=p/vec2(44,30)-vec2(0,184.0/30.0);
    float r=length(pond)*(1.0+.06*sin(p.x*.12+p.y*.09));
    float ring=(1.0-smoothstep(1.5,2.4,r))*smoothstep(.95,1.3,r);
    float clump=smoothstep(.50,.64,terrVNoise(p*.045+vec2(3,11)));
    return max(density,ring*.55*clump*smoothstep(173.0,202.0,p.y));
}
float woodlandCover(vec2 p) {
    if(splat==2) return smoothstep(.10,.70,trainingWoodland(p));
    if(splat==3) return 0.0;
    float habitat=smoothstep(1.6,2.6,worldPos.y)*(1.0-smoothstep(90.0,95.0,worldPos.y));
    return smoothstep(.10,.70,pineBiome(p))*habitat;
}

// Four materials share one texture binding. Insets and capped mip levels keep
// neighboring atlas quadrants out of the filter footprint. World-space warping
// breaks up repeats without extra geometry or texture lookups.
// Stochastic rotated sampling inside an atlas quadrant — no mirror-grid repeats.
vec3 floorTile(vec2 p, vec2 quadrant) {
    vec2 uv = p / 1.8;
    vec2 size = vec2(textureSize(forestMap, 0));
    vec2 dx = dFdx(uv) * 0.5, dy = dFdy(uv) * 0.5;
    float lod = clamp(log2(max(max(length(dx * size), length(dy * size)), 1.0)), 0.0, 5.0);
    vec2 pad = vec2(1.5 * exp2(ceil(lod))) / size;
    vec2 lo = quadrant * 0.5 + pad, hi = (quadrant + 1.0) * 0.5 - pad;

    vec2 sk = mat2(1.0, 0.0, -0.57735027, 1.15470054) * uv;
    vec2 ic = floor(sk), f = fract(sk);
    vec2 i0 = ic;
    vec2 i1 = ic + (f.x > f.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
    vec2 i2 = ic + vec2(1.0, 1.0);
    vec3 w = f.x > f.y ? vec3(1.0 - f.x, f.x - f.y, f.y)
                       : vec3(1.0 - f.y, f.y - f.x, f.x);
    w = w * w * (3.0 - 2.0 * w);
    w /= (w.x + w.y + w.z);

    vec2 h0 = hash22(i0 + quadrant * 17.0);
    vec2 h1 = hash22(i1 + quadrant * 17.0);
    vec2 h2 = hash22(i2 + quadrant * 17.0);
    float a0 = h0.x * 6.2831853, a1 = h1.x * 6.2831853, a2 = h2.x * 6.2831853;
    vec2 u0 = fract(mat2(cos(a0), -sin(a0), sin(a0), cos(a0)) * uv + h0);
    vec2 u1 = fract(mat2(cos(a1), -sin(a1), sin(a1), cos(a1)) * uv + h1);
    vec2 u2 = fract(mat2(cos(a2), -sin(a2), sin(a2), cos(a2)) * uv + h2);
    return textureLod(forestMap, mix(lo, hi, u0), lod).rgb * w.x
         + textureLod(forestMap, mix(lo, hi, u1), lod).rgb * w.y
         + textureLod(forestMap, mix(lo, hi, u2), lod).rgb * w.z;
}
vec3 woodlandFloor(vec3 p, float coniferMix, float rootRing) {
    float broad=terrVNoise(p.xz*.035+vec2(13,41));
    float damp=terrVNoise(p.xz*.13+vec2(-8,17));
    float broken=terrVNoise(p.xz*.42+vec2(31,-4));
    vec2 warp=vec2(broad-.5,damp-.5)*1.4;
    vec2 rotated=vec2(p.x*.8-p.z*.6,p.x*.6+p.z*.8)+warp;
    // loadTexture flips the image: its top row occupies upper GL quadrants.
    vec3 moss=floorTile(p.xz+warp,vec2(0,1));
    vec3 needles=floorTile(rotated,vec2(1,1));
    vec3 leaves=floorTile(p.xz*vec2(-1,1)+warp,vec2(0,0));
    vec3 soil=floorTile(rotated*1.17,vec2(1,0));
    // Conifers drop dense reddish-brown needle beds; broadleaves drop leaf litter + moss.
    float mossBias=mix(.22,.52,coniferMix);
    float mossWeight=smoothstep(mossBias,mossBias+.34,.60*damp+.28*broad+.12*broken);
    float leafNoise=smoothstep(.38,.72,terrVNoise(p.xz*.075+vec2(53,9)));
    float leafWeight=mix(mix(.45,.92,leafNoise), leafNoise*.25, coniferMix);
    float bare=smoothstep(.60,.80,.7*broken+.3*(1.0-damp))*.65;
    vec3 coniferTone=needles*vec3(1.06,.94,.84);
    vec3 litter=mix(coniferTone,leaves*vec3(1.04,.99,.88),leafWeight);
    vec3 floorCol=mix(litter,moss,mossWeight*(1.0-.55*rootRing));
    // Tight dark humus / exposed root earth right around each tree base.
    float humus=clamp(bare + rootRing*(.62+.28*broken), 0.0, 1.0);
    vec3 rootEarth=soil*vec3(.72,.66,.58);
    floorCol=mix(floorCol,rootEarth,humus);
    floorCol*=1.0-.24*rootRing;
    return floorCol*(.88+.18*broad);
}
vec3 woodlandFloor(vec3 p) { return woodlandFloor(p, 0.5, 0.0); }
