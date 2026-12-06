#version 120

// 今回使うテクスチャ
// 各ボクセルに保存した密度を取得する。0は空間、正の値は透過光を減らす雲を表す。
uniform sampler3D densityTexture;

// NDC座標から求めたクリップ空間をワールド空間に変換するための逆関数
uniform mat4 inverseViewProjection;
// 密度場が存在する範囲(x, y, zの範囲)
uniform vec3 boxMin;
uniform vec3 boxMax;

// レイのサンプリング間隔
uniform float stepSize;
// 光の減衰の強さ
uniform float extinction;
// 背景色
uniform vec3 backgroundColor;
// 今回の平面空間
varying vec2 rayNdc;

// 今回の処理ではレイ(ベクトル)の長さ(スカラー)が(enter～leave)の範囲だけサンプリングしたらいいよ
// という範囲を軸ごとに絞る関数。
// originは始点、lowerとupperはその軸の最小と最大
// レイがある軸の下限・上限の間に入る区間を求め、他の軸で求めた区間との共通部分を更新する。
bool clipAxis(
    float origin,
    float direction,
    float lower,
    float upper,
    inout float enter,
    inout float leave
) {
	// ベクトルの成分のうち、この軸方向がほとんどない場合、
    // 始点がこの軸の範囲内にあるかだけを確認する。(視点の値からずっと変わらないから)
    if (abs(direction) < 0.000001) {
        return origin >= lower && origin <= upper;
    }

	// その軸の最小座標・最大座標に
    // レイが到達するまでの距離を計算する。
    // 方向が負なら下側の平面へ到達する時刻aの方が後になる。minとmaxで進入時刻と退出時刻を区別する。
    float a = (lower - origin) / direction;
    float b = (upper - origin) / direction;

    // 既存の交差区間と、
    // 今回の軸における交差区間の共通部分を取る。
    enter = max(enter, min(a, b));
    leave = min(leave, max(a, b));

	// 共通区間が存在するかを返す。
    return enter <= leave;
}

// この画素を通るワールド空間のレイを再構成し、密度のある範囲をたどって表示色に変換する。
void main() {
    // この画面ピクセルに対応する、near/far面上の3D座標。
	// NDC空間をワールド空間に逆変換
    vec4 nearPoint =
        inverseViewProjection * vec4(rayNdc, -1.0, 1.0);
    vec4 farPoint =
        inverseViewProjection * vec4(rayNdc, 1.0, 1.0);

	// near面上のワールド
    // 逆変換後は同次座標なので、wで割る。近平面と遠平面の両点を使うため平行投影と透視投影の両方を扱える。
    vec3 origin = nearPoint.xyz / nearPoint.w;
    vec3 farPosition = farPoint.xyz / farPoint.w;
    vec3 direction = normalize(farPosition - origin);

    // レイの初期範囲はカメラの近平面から遠平面まで。各軸の境界でこの範囲を狭める。
    float enter = 0.0;
    float leave = length(farPosition - origin);

    bool hit = clipAxis(
        origin.x, direction.x,
        boxMin.x, boxMax.x, enter, leave);

    if (hit) {
        hit = clipAxis(
            origin.y, direction.y,
            boxMin.y, boxMax.y, enter, leave);
    }

    if (hit) {
        hit = clipAxis(
            origin.z, direction.z,
            boxMin.z, boxMax.z, enter, leave);
    }

    // 交差しない、または長さがないレイはサンプルせず、背景色を描く。
    if (!hit || leave <= enter) {
        gl_FragColor = vec4(backgroundColor, 1.0);
        return;
    }

    // 最大1024回で交差区間を最後まで進めるようにする。
    float ds = max(stepSize, (leave - enter) / 1024.0);
    float t = enter;

    // 最初は光がすべて通る。各区間の透過率を掛け合わせ、手前で遮られたぶんは奥の寄与を弱くする。
    float transmittance = 1.0;
    vec3 accumulatedColor = vec3(0.0);

    for (int i = 0; i < 1024; ++i) {
        if (t >= leave || transmittance < 0.005) {
            break;
        }

        // 最後の区間は箱の外へはみ出さない長さにする。
        // 区間の中央を1回サンプルし、区間の長さを重みとして扱う。
        float segmentLength = min(ds, leave - t);
        vec3 position =
            origin + direction * (t + segmentLength * 0.5);

        // ボリュームのワールド座標を、3Dテクスチャの各軸で0〜1の座標へ変換する。
        vec3 uvw = (position - boxMin) / (boxMax - boxMin);
        float density = texture3D(densityTexture, uvw).r;

        // 区間を通過した後に残る光の割合。
        // 同じ密度でも通る距離が長ければ不透明になる。区間ごとの指数減衰を積にするとレイ全体の透過率が求まる。
        float segmentTransmittance =
            exp(-extinction * density * segmentLength);

        float alpha = 1.0 - segmentTransmittance;

        // 手前を通過した光の割合とこの区間の不透明度の積だけ、白い雲の色を加える。
        accumulatedColor +=
            transmittance * alpha * vec3(1.0);

        transmittance *= segmentTransmittance;
        t += segmentLength;
    }

    // 残った透過率で、表示用の背景色を合成する。
    vec3 color =
        accumulatedColor + transmittance * backgroundColor;

    // 背景に合成済みの色を不透明な画素として返す。変数transmittanceは雲の実質的な透明度だが、出力Aは1になる。
    gl_FragColor = vec4(color, 1.0);
}
