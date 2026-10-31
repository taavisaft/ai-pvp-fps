uniform sampler2D roadSurfaceMap;
uniform sampler2D roadGravelMap;
const float ROAD_HALF=5.0, ROAD_SHOULDER=6.8;
float trainingRoadOffset(vec2 p) {
    float x=200.0+65.0*sin(p.y*.003)+35.0*sin(p.y*.006+1.0);
    float slope=.195*cos(p.y*.003)+.21*cos(p.y*.006+1.0);
    return (p.x-x)/sqrt(1.0+slope*slope);
}
float trainingAccessDistance(vec2 p) {
    float end=200.0+65.0*sin(-82.0*.003)+35.0*sin(-82.0*.006+1.0);
    return length(p-vec2(clamp(p.x,0.0,end),-82.0));
}
float trainingParkingDistance(vec2 p) {
    vec2 q=abs(p-vec2(0,-82))-vec2(60,12);
    return length(max(q,0.0))+min(max(q.x,q.y),0.0);
}
float trainingPavementEdge(vec2 p) {
    return min(abs(trainingRoadOffset(p))-ROAD_SHOULDER,
               min(trainingAccessDistance(p)-4.8,trainingParkingDistance(p)-1.2));
}
vec3 trainingRoadColor(vec3 p,float offset) {
    float d=abs(offset);
    // One tile per lane; the source's main seam sits on the road centreline.
    vec2 asphaltUV=vec2(offset/ROAD_HALF+.125,p.z/ROAD_HALF);
    vec3 asphalt=texture(roadSurfaceMap,asphaltUV).rgb;
    asphalt*=.96+.08*vnoise(p.xz*.17);
    float tracks=exp(-pow((d-2.55)/.85,2.0));
    asphalt*=1.0-.045*tracks;
    float aa=max(.025,fwidth(offset));
    float edge=1.0-smoothstep(.055-aa,.055+aa,abs(d-4.60));
    if(offset<0.0) edge*=smoothstep(3.8,5.2,abs(p.z+82.0));
    float dash=1.0-smoothstep(2.8,3.0,abs(mod(p.z+6.0,12.0)-6.0));
    float center=(1.0-smoothstep(.06-aa,.06+aa,d))*dash;
    float paint=.78+.22*texture(roadSurfaceMap,asphaltUV).r;
    asphalt=mix(asphalt,vec3(.68,.67,.60),max(edge,center)*paint);
    vec3 gravel=texture(roadGravelMap,vec2(offset,p.z)/2.0).rgb;
    return mix(asphalt,gravel,smoothstep(ROAD_HALF-.03,ROAD_HALF+.03,d));
}
vec3 trainingPavementColor(vec3 p,float offset) {
    if(abs(offset)<ROAD_HALF) return trainingRoadColor(p,offset);
    float parking=trainingParkingDistance(p.xz);
    float access=trainingAccessDistance(p.xz);
    if(parking<0.0) {
        vec3 asphalt=texture(roadSurfaceMap,vec2(p.x,p.z)/5.0).rgb;
        float aa=max(.02,fwidth(p.x));
        float stripe=1.0-smoothstep(.055-aa,.055+aa,abs(mod(p.x+56.0,2.8)-1.4));
        float row=abs(p.z+82.0);
        stripe*=step(abs(p.x),56.0)*step(6.0,row)*step(row,11.2);
        float ends=1.0-smoothstep(.04,.10,abs(row-11.2));
        ends*=step(abs(p.x),56.0);
        return mix(asphalt,vec3(.68,.67,.60),max(stripe,ends)*.85);
    }
    if(access<3.5) {
        vec2 uv=vec2((p.z+82.0)/3.5+.125,p.x/3.5);
        vec3 asphalt=texture(roadSurfaceMap,uv).rgb;
        float edge=1.0-smoothstep(.04,.11,abs(abs(p.z+82.0)-3.15));
        edge*=smoothstep(58.0,63.0,p.x)*smoothstep(5.0,7.0,abs(offset));
        return mix(asphalt,vec3(.68,.67,.60),edge*.85);
    }
    if(min(parking-1.2,access-4.8)<0.0) return texture(roadGravelMap,p.xz/2.0).rgb;
    return trainingRoadColor(p,offset);
}
