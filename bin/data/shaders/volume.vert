#version 120

// Ndc は、Normalized Device Coordinates（正規化デバイス座標）
// つまり今回の画面表示の座標の定義
// 矩形の四隅を構成する4つの頂点がofApp.cppから渡される
varying vec2 rayNdc;

void main() {
    // 渡された4つの頂点をもとに補完を行い平面空間を作る
	// .fragでは、この平面空間をもとに処理を進めていく
    rayNdc = gl_Vertex.xy;
    gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0);
}
