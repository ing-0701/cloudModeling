#version 120

// 今回使うテクスチャ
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
    float a = (lower - origin) / direction;
    float b = (upper - origin) / direction;

    // 既存の交差区間と、
    // 今回の軸における交差区間の共通部分を取る。
    enter = max(enter, min(a, b));
    leave = min(leave, max(a, b));

	// 共通区間が存在するかを返す。
    return enter <= leave;
}

void main() {
    // この画面ピクセルに対応する、near/far面上の3D座標。
	// NDC空間をワールド空間に逆変換
    vec4 nearPoint =
        inverseViewProjection * vec4(rayNdc, -1.0, 1.0);
    vec4 farPoint =
        inverseViewProjection * vec4(rayNdc, 1.0, 1.0);

	// near面上のワールド
    vec3 origin = nearPoint.xyz / nearPoint.w;
    vec3 farPosition = farPoint.xyz / farPoint.w;
    vec3 direction = normalize(farPosition - origin);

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

    if (!hit || leave <= enter) {
        gl_FragColor = vec4(backgroundColor, 1.0);
        return;
    }

    // 最大1024回で交差区間を最後まで進めるようにする。
    float ds = max(stepSize, (leave - enter) / 1024.0);
    float t = enter;

    float transmittance = 1.0;
    vec3 accumulatedColor = vec3(0.0);

    for (int i = 0; i < 1024; ++i) {
        if (t >= leave || transmittance < 0.005) {
            break;
        }

        // 最後の区間は箱の外へはみ出さない長さにする。
        float segmentLength = min(ds, leave - t);
        vec3 position =
            origin + direction * (t + segmentLength * 0.5);

        vec3 uvw = (position - boxMin) / (boxMax - boxMin);
        float density = texture3D(densityTexture, uvw).r;

        // 区間を通過した後に残る光の割合。
        float segmentTransmittance =
            exp(-extinction * density * segmentLength);

        float alpha = 1.0 - segmentTransmittance;

        accumulatedColor +=
            transmittance * alpha * vec3(1.0);

        transmittance *= segmentTransmittance;
        t += segmentLength;
    }

    // 残った透過率で、表示用の背景色を合成する。
    vec3 color =
        accumulatedColor + transmittance * backgroundColor;

    gl_FragColor = vec4(color, 1.0);
}
