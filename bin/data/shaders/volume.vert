// 互換プロファイルの組み込み頂点属性を使う。GLSLのバージョン指定は先頭に残す。
#version 120

// Ndc は、Normalized Device Coordinates（正規化デバイス座標）
// つまり今回の画面表示の座標の定義
// 矩形の四隅を構成する4つの頂点がofApp.cppから渡される
varying vec2 rayNdc;

// 描画される矩形はボリュームの表面ではなく、フラグメントごとに視線を作るための全画面のポリゴン。
void main() {
    // 渡された4つの頂点をもとに補完を行い平面空間を作る
	// .fragでは、この平面空間をもとに処理を進めていく
    rayNdc = gl_Vertex.xy;
    // 入力はすでにクリップ座標なので、ここではカメラ行列を掛けず、そのまま画面に送る。
    gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0);
}
