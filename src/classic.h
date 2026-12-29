#pragma once
namespace classic {
// Fixed-size 5x7 glyphs, encoded as rows. Both depth layers run in one draw.
constexpr char matrix[] = R"(
cbuffer Scene : register(b0) {
    float2 resolution; float time; float audio; float2 mouse;
};
float hash(float n) { return frac(sin(n)*4372.71); }
float glyph(float2 p, float value) {
    int2 b=int2(floor(p));
    if (b.x<0 || b.x>4 || b.y<0 || b.y>6) return 0;
    int k=int(value*16);
    uint digits[16]={
        0x1d18c62e,0x08c2108e,0x1d10911f,0x3e11142e,
        0x04654be2,0x3f0f043e,0x1d0f462e,0x3e111084,
        0x1d17462e,0x1d18bc2e,0x1d18fe31,0x3d17863e,
        0x1d18422e,0x3d18c63e,0x3f0f421f,0x3f0f4210
    };
    int row = min(b.y,5);
    if (b.y>=4) row=b.y-1;
    uint pattern=digits[k];
    float lit=(pattern >> (5*(5-row)+4-b.x)) & 1;
    return lit*(1-.26*smoothstep(.24,.5,max(abs(frac(p.x)-.5),abs(frac(p.y)-.5))));
}
float3 layer(float2 q,float size,float seed,float pointer) {
    float2 uv=q/float2(size*.76,size);
    float col=floor(uv.x);
    float key=hash(col*23.1+seed+403.);
    uv.y+=key*82-time*(.28+key*.45);
    float2 tile=floor(uv);
    float speed=4+key*13;
    float age=time*speed+hash(col*6.21+seed)*78;
    float period=25+floor(45*hash(col+seed*.8));
    float dist=frac((floor(age)-tile.y)/period)*period;
    float fade=exp2(-dist*(.145-.07*pointer));
    float head=1-saturate(dist);
    float value=hash(dot(tile,float2(12.45,4.69))+seed+floor(age*.19));
    float2 local=frac(uv);
    float ink=glyph(local*float2(7,9)-1,value);
    float halo=exp2(-7*dot(local-.5,local-.5));
    float3 tint=lerp(float3(.022,.97,.39),float3(.07,.65,.55),key);
    tint=lerp(tint,float3(.26,.82,1),pointer);
    return (tint+head*float3(.73,.58,.62))*(fade+.025+pointer*.095)*(ink+.32*halo);
}
float4 main(float4 pos:SV_Position):SV_Target {
    float2 q=pos.xy/resolution.y;
    float2 m=mouse/resolution.y;
    float2 delta=q-m;
    float pointer=exp2(-65*dot(delta,delta));
    float2 p=q+delta*(.18*pointer);
    float3 c=float3(.0015,.019,.023);
    c+=layer(p+.018*m,.012,7.63,pointer)*.31;
    c+=layer(p+.005*m,.021,3.17,pointer)*(.96+.47*audio);
    c+=float3(.018,.12,.13)*pointer;
    c*=1-.37*smoothstep(.23,.78,length((pos.xy/resolution)-.5));
    return float4(c,1);
})";

constexpr char sunset[] = R"(
cbuffer Scene : register(b0) {
    float2 resolution; float time; float audio; float2 mouse;
};
float hash(float2 p) {
    float3 t=frac(p.xyx*.1031);
    t+=dot(t,t.yzx+33.33);
    return frac((t.x+t.y)*t.z);
}
float mountains(float x,float z) {
    float s=.5+.22*sin(x*7+z)+.13*sin(x*23)+.09*sin(x*40+z)+.045*sin(91*x)+.024*sin(156*x);
    return s*smoothstep(.09,.85,abs(x));
}
float4 main(float4 pos:SV_Position):SV_Target {
    float2 p=(pos.xy-resolution*.5)/resolution.y;
    float2 gaze=mouse/resolution-.5;
    p.y=-p.y+.08-gaze.y*.035;
    float px=1/resolution.y;
    float x=p.x+.038*gaze.x;
    float2 delta=float2(x,p.y-.155);
    float d=length(delta);
    float3 horizon=float3(.99,.25,.36);
    float3 top=float3(.036,.016,.133);
    float3 band=float3(.32,.07,.45);
    float3 color=lerp(lerp(horizon,band,smoothstep(-.05,.24,p.y)),top,smoothstep(.22,.55,p.y));
    float2 grid=float2(x,p.y)*39;
    float2 id=floor(grid);
    float k=hash(id);
    float2 a=frac(grid)-.2-.6*frac(k*float2(17,41));
    color+=step(.67,k)*smoothstep(.14,.55,p.y)*(.72+.22*sin(18*k+time))*
        exp2(-dot(a,a)*560)*float3(.84,.75,1);
    color+=float3(1,.33,.04)*exp2(-6.7*d)*(.68+audio*.25);
    float3 disk=lerp(float3(1,.08,.42),float3(1,.925,.4),smoothstep(-.02,.32,p.y));
    float y=delta.y+.19;
    float stripe=abs(frac(y*38-.14*time)-.5);
    float slices=1-smoothstep(.22+.29*smoothstep(-.015,.234,y),.248+.29*smoothstep(-.015,.234,y),stripe);
    color=lerp(color,disk,slices*(1-smoothstep(.186-px,.186+px,d)));
    float h=.32*mountains(x+.015*gaze.x,3);
    color=lerp(color,lerp(float3(.86,.19,.38),float3(.19,.071,.32),smoothstep(0,.15,p.y)),
               1-smoothstep(h-px,h+px,p.y));
    h=.20*mountains(1.38*(x+.05*gaze.x),6);
    color=lerp(color,lerp(float3(.23,.043,.27),float3(.045,.02,.17),smoothstep(.0,.08,p.y)),
               1-smoothstep(h-px,h+px,p.y));
    float u=max(.001,-p.y);
    float2 plane=float2(p.x+.11*gaze.x,1.0)/(.55+u*36);
    plane*=float2(49,28);
    plane.y+=time*1.4;
    float2 size=max(fwidth(plane),.0001);
    float2 cell=abs(frac(plane-.5)-.5)/size;
    float wire=min(cell.x,cell.y);
    float3 floorColor=lerp(float3(.25,.045,.31),float3(.022,.012,.105),smoothstep(.0,.325,u));
    float3 tint=lerp(float3(1,.095,.56),float3(.20,.34,1.),smoothstep(.01,.36,u));
    floorColor+=tint*(exp2(-wire*wire*1.04)+.28*exp2(-wire*.45))*smoothstep(.0,.063,u);
    floorColor+=float3(.6,.026,.15)*exp2(-5*abs(x)-11*u);
    color=lerp(color,floorColor,1-smoothstep(-px,px,p.y));
    color+=float3(.95,.33,.22)*exp2(-185*abs(p.y));
    return float4(color*(1-.25*smoothstep(.31,1.08,length(p))),1);
})";
} // namespace classic
