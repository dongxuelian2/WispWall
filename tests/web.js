const ctx = document.querySelector("canvas").getContext("2d");
ctx.fillRect(0, 0, 128, 128);
const gl = document.createElement("canvas").getContext("webgl");
if (gl) {
    gl.clearColor(0, 1, 0, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
    const rgba = new Uint8Array(4);
    gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, rgba);
    if (rgba[1] === 255 && ctx.getImageData(1, 1, 1, 1).data[3] === 255) document.title = "ready";
}
window.addEventListener("mousedown", () => { document.title = "clicked"; });
