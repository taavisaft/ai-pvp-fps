#version 330 core
uniform mat4 view;
uniform mat4 proj;
uniform vec3 boundsLo;
uniform vec3 boundsHi;
const int corners[36]=int[36](0,2,1,1,2,3,4,5,6,5,7,6,0,1,4,1,5,4,
                            2,6,3,3,6,7,0,4,2,2,4,6,1,3,5,3,7,5);
void main() {
    int corner=corners[gl_VertexID];
    vec3 t=vec3(corner&1,(corner>>1)&1,(corner>>2)&1);
    gl_Position=proj*view*vec4(mix(boundsLo,boundsHi,t),1.0);
}
