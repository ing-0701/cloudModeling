#include "ofApp.h"
#include "VolumeOptimizer.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

//--------------------------------------------------------------
// ブラシとUIを整えた後、3D用のカメラ、画面サイズのFBO、シェーダーを初期化する。
void ofApp::setup() {
	ofLogToConsole();

	ofSetWindowTitle("Cloud Modeling - Paint");
	ofSetVerticalSync(true);

	// GUI作成前にブラシの初期値を設定する。
	auto settings = editor.paint.getBrushSettings();

	settings.size = 2.4f; // 直径120px
	settings.eraserSize = 2.4f; // 消しゴムも初期直径120px
	settings.color = ofColor(255, 255, 255, 128);
	settings.isPen = true;
	settings.eraserAlpha = 128.0f;
	settings.angleDegrees = 0.0f;
	settings.randomAngleDegrees = 180.0f;
	settings.spacingPx = 36.0f;

	editor.paint.setBrushSettings(settings);

	// UIの配置はcloudModeling側で指定する。
	const float uiX = canvasSettings.width + 8.0f;
	const float backgroundWidth = 140.0f;

	// キャンバスに重ねる3D表示の不透明度。
	overlayOpacity.setup("3D overlay", 0.0f, 0.0f, 1.0f, 256.0f, 20.0f);
	overlayOpacity.setPosition(uiX, 500.0f);

	paintcoreui::PaintEditorLayout layout;

	// カラーピッカーは従来と同じ位置。
	layout.colorPickerPosition = { uiX, 20.0f };

	// カラーピッカーとHueスライダーの下。
	layout.brushPanelPosition = { uiX, 324.0f };

	// 不透明度スライダーの下。
	// 追加・削除ボタンと、その下の一覧をまとめて配置する。
	// レイヤー欄の先頭は3D overlayの下端から求め、上下が重ならない間隔を設ける。
	layout.layerAreaPosition = {
		uiX,
		overlayOpacity.getPosition().y + overlayOpacity.getHeight() + 12.0f
	};

	layout.visibleLayerRows = 3;
	layout.backgroundWidth = backgroundWidth;

	layout.addLayerButtonSize = { 256.0f, 24.0f };
	layout.deleteLayerButtonSize = { 256.0f, 24.0f };
	layout.layerRowSize = { 256.0f, 22.0f };

	// 選択中のレイヤーに作用するPaintCore側のスライダーを表示する。アプリ側の3D overlayとは別の設定。
	layout.showLayerOpacity = true;
	layout.layerOpacitySliderSize = { 256.0f, 24.0f };

	layout.backgroundButtonHeight = 22.0f;
	layout.backgroundHueSize.y = 24.0f;
	layout.backgroundButtonPosition = {
		layout.brushPanelPosition.x + layout.brushPanelWidth + 8.0f,
		layout.brushPanelPosition.y
	};

	// 直方体ガイドのUI
	guideOpacity.setup("3D overlay 2", 0.0f, 0.0f, 1.0f, 256.0f, 24.0f);

	xLength.setup("x length", 200.0f, 50.0f, 500.0f, 256.0f, 24.0f);
	yLength.setup("y length", 200.0f, 50.0f, 500.0f, 256.0f, 24.0f);
	zLength.setup("z length", 200.0f, 50.0f, 500.0f, 256.0f, 24.0f);

	// レイヤー一覧の下端から16px空けて配置する
	const float guideY = layout.layerAreaBottom() + 16.0f;

	guideOpacity.setPosition(uiX, guideY);
	xLength.setPosition(uiX, guideY + 28.0f);
	yLength.setPosition(uiX, guideY + 56.0f);
	zLength.setPosition(uiX, guideY + 84.0f);

	editor.setup(layout);

	cloudStamp = std::make_shared<ofImage>();
	cloudStampLoaded = cloudStamp->load("cloudTexture1.png");

	if (!cloudStampLoaded) {
		ofLogError("cloudModeling")
			<< "Failed to load bin/data/cloudTexture1.png";
	}

	// アプリで用意した雲の素材を、PaintCoreのペン・消しゴムの共通スタンプとして使う。
	editor.paint.engine.brush.setImageStamp(cloudStamp);

	// ここまでがペイントソフト

	camera.setDistance(initialCameraDistance);
	// 操作領域はウィンドウ座標で指定する。下側の3Dビューだけがカメラ入力を受ける。
	camera.setControlArea(ofRectangle(
		0, canvasSettings.height,
		canvasSettings.width, canvasSettings.height));
	light.setPointLight();
	light.setPosition(-250, 300, 350);

	// 3Dの描画先はキャンバスと同じ画素数。メッシュの前後関係を描けるよう深度を確保する。
	ofFbo::Settings s3D;
	s3D.width = canvasSettings.width;
	s3D.height = canvasSettings.height;
	s3D.useDepth = true;

	fbo3D.allocate(s3D);

	// 直方体ガイド用の透過FBO
	guideFbo.allocate(
		canvasSettings.width,
		canvasSettings.height,
		GL_RGBA);

	// 以前の合成画像を受けるバッファ。現在のメッシュとボリュームはレイヤーを個別に読む。
	mergedFbo.allocate(
		canvasSettings.width,
		canvasSettings.height,
		GL_RGBA32F);

	if (!volumeShader.load("shaders/volume")) {
		ofLogError("cloudModeling")
			<< "Failed to load volume shaders.";
	}
}

//--------------------------------------------------------------
// 現状はアプリ独自の毎フレーム更新を置いていない。カメラの入力処理はofEasyCamが受け持つ。
void ofApp::update() {
}

//--------------------------------------------------------------
// まずペイント画面を描き、3Dの描画結果をその下と必要に応じてキャンバス上へ表示する。
void ofApp::draw() {
	ofBackground(35);
	editor.draw();

	if (!cloudStampLoaded) {
		ofPushStyle();

		ofSetColor(255, 80, 80);
		ofDrawBitmapString(
			"Failed to load bin/data/cloudTexture1.png",
			10,
			canvasSettings.height + 30);

		ofPopStyle();
	}

	// 以下3D

	fbo3D.begin();
	ofPushStyle();

	ofClear(editor.paint.getBackground() * 0.8f);

	// FBO内では表示領域の原点が左上の(0, 0)になる。入力用のウィンドウ座標とは区別する。
	camera.begin(
		ofRectangle(0, 0, canvasSettings.width, canvasSettings.height));

	// 画面に出す対象を切り替える。メッシュは深度テストと照明、ボリュームはレイマーチングを使う。
	if (showVolume) {
		drawVolume();
	} else {
		ofEnableDepthTest();
		ofEnableLighting();
		light.enable();

		ofSetColor(220);
		mesh.drawFaces();

		light.disable();
		ofDisableLighting();
		ofDisableDepthTest();
	}

	camera.end();

	ofPopStyle();
	fbo3D.end();

	// ガイドが表示されているときだけFBOを更新する
	if (guideOpacity > 0.0f) {
		drawGuideBox();
	}

	ofPushStyle();
	ofSetColor(255);
	fbo3D.draw(0, canvasSettings.height, canvasSettings.width, canvasSettings.height);

	// 同じ3D画像をキャンバス上にも重ねる（ペイント画像には含めない）。
	if (overlayOpacity > 0.0f) {
		ofEnableAlphaBlending();
		ofSetColor(255, 255, 255, 255.0f * static_cast<float>(overlayOpacity));
		fbo3D.draw(0, 0, canvasSettings.width, canvasSettings.height);
	}

	// 直方体のガイドをキャンバスの最前面に重ねる
	if (guideOpacity > 0.0f) {
		ofEnableAlphaBlending();
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

		const float alpha = 255.0f * static_cast<float>(guideOpacity);
		ofSetColor(alpha, alpha, alpha, alpha);

		guideFbo.draw(
			0, 0,
			canvasSettings.width,
			canvasSettings.height);

		ofEnableAlphaBlending();
	}

	ofPopStyle();

	drawViewGizmo();
	overlayOpacity.draw();

	guideOpacity.draw();
	xLength.draw();
	yLength.draw();
	zLength.draw();
}

//--------------------------------------------------------------
// 軸切り替えと3D生成のショートカットを先に処理し、残りをペイントのキー操作へ渡す。
void ofApp::keyPressed(int key) {
	const bool ctrl = ofGetKeyPressed(OF_KEY_CONTROL);
	const bool shift = ofGetKeyPressed(OF_KEY_SHIFT);
	const int axis = (key == 'x' || key == 'X') ? 0
		: (key == 'y' || key == 'Y')			? 1
		: (key == 'z' || key == 'Z')			? 2
												: -1;

	if (!ctrl && !ofGetKeyPressed(OF_KEY_ALT) && axis >= 0) {
		// キーを押し続けたときのリピートで表裏が連続反転しないようにする。
		if (!axisKeyDown[axis]) {
			axisKeyDown[axis] = true;
			snapCameraToAxis(axis);
		}
		return;
	}

	// 文字の大小と、環境によってCtrlと同時に通知される制御文字の両方を受け付ける。
	const bool isM = key == 'm' || key == 'M' || key == 13;
	const bool isV = key == 'v' || key == 'V' || key == 22;

	// V単独でガイドの3面を画像として保存する
	if (isV && !ctrl && !shift && !ofGetKeyPressed(OF_KEY_ALT)) {

		if (!exportKeyDown) {
			exportKeyDown = true;
			exportGuideFaces();
		}

		return;
	}

	const bool volumeShortcut = isV && shift && !ctrl && !ofGetKeyPressed(OF_KEY_ALT);

	if ((ctrl && isM) || volumeShortcut) {
		// 生成には確定画像を使うため、プレビュー中のストロークがある場合は開始しない。
		if (editor.paint.isDrawing()) {
			ofLogWarning("cloudModeling")
				<< "Generation skipped: stroke in progress.";
			return;
		}

		if (volumeShortcut) {
			if (!exportKeyDown) {
				exportKeyDown = true;
				generateVolume(); // Shift+V
			}
		} else {
			generateMesh(); // Ctrl+M
			showVolume = false;
		}

		return;
	}

	editor.keyPressed(key);
}

//--------------------------------------------------------------
// 離した軸キーの状態を解除し、次の押下で再び視点を切り替えられるようにする。
void ofApp::keyReleased(int key) {
	if (key == 'x' || key == 'X') axisKeyDown[0] = false;
	if (key == 'y' || key == 'Y') axisKeyDown[1] = false;
	if (key == 'z' || key == 'Z') axisKeyDown[2] = false;

	if (key == 'v' || key == 'V' || key == 22) {
		exportKeyDown = false;
	}
}

//--------------------------------------------------------------
// 指定した軸から原点を等倍の平行投影で見る。同じ軸の正面にいた場合は反対側に移動する。
void ofApp::snapCameraToAxis(int axis) {
	glm::vec3 direction(0.0f);
	direction[axis] = 1.0f;

	const glm::vec3 offset = camera.getGlobalPosition()
		- camera.getTarget().getGlobalPosition();
	const glm::vec3 target(0.0f);
	const float currentDistance = glm::length(offset);
	const float distance = initialCameraDistance;

	// 実際の位置と向きから判定するため、マウスで回した後も正しく切り替わる。
	if (currentDistance > 0.0f
		&& glm::dot(offset / currentDistance, direction) > 0.9999f
		&& glm::dot(camera.getZAxis(), direction) > 0.9999f) {
		direction = -direction;
	}

	// 慣性・移動・拡大縮小をリセットし、原点を等倍の平行投影で見る。
	camera.reset();
	camera.setScale(1.0f);
	camera.setTarget(target);
	camera.setPosition(target + direction * distance);

	// Y軸から見下ろす・見上げる場合はYを上方向に使えないため、Z方向を基準に画面の向きを決める。
	const glm::vec3 up = axis == 1
		? glm::vec3(0, 0, -direction.y)
		: glm::vec3(0, 1, 0);
	camera.lookAt(target, up);
	camera.setDistance(distance);
	camera.enableOrtho();
}

//--------------------------------------------------------------
// ボタンを押していない移動には、アプリ側の追加動作を割り当てていない。
void ofApp::mouseMoved(int x, int y) {
}

//--------------------------------------------------------------
// 押し始めた場所で判断するため、描画中にカーソルが3D領域へ移っても投影を切り替えない。
void ofApp::mouseDragged(int x, int y, int button) {
	if (button == cameraDragButton && camera.getOrtho()) {
		// 3D領域で始まったドラッグだけ、通常の透視投影へ戻す。
		camera.disableOrtho();
		camera.setScale(1.0f);
	}
	editor.mouseDragged(x, y, button);
}

//--------------------------------------------------------------
// 3Dドラッグの開始を覚えたうえで、必要なクリックだけをペイントUIへ渡す。
void ofApp::mousePressed(int x, int y, int button) {
	if (camera.getControlArea().inside(x, y)) {
		cameraDragButton = button;
	}

	if (button != OF_MOUSE_BUTTON_LEFT
		|| editor.paint.isDrawing()) {
		return;
	}

	// 画像の読み込み失敗で止めるのはキャンバスへの描画。操作欄のボタン類は引き続き使える。
	const bool insideCanvas = x >= 0
		&& y >= 0
		&& x < canvasSettings.width
		&& y < canvasSettings.height;

	if (insideCanvas && !cloudStampLoaded) {
		return;
	}

	editor.mousePressed(x, y, button);
}

//--------------------------------------------------------------
// ドラッグボタンの記録を解除し、PaintEditorにもストロークやレイヤー操作の終了を伝える。
void ofApp::mouseReleased(int x, int y, int button) {
	if (button == cameraDragButton) {
		cameraDragButton = -1;
	}
	editor.mouseReleased(x, y, button);
}

//--------------------------------------------------------------
// ペイント側には縦スクロール量を渡す。どの領域でレイヤー一覧を動かすかはPaintEditorが判断する。
void ofApp::mouseScrolled(
	int x, int y, float scrollX, float scrollY) {
	editor.mouseScrolled(scrollY);
}

//--------------------------------------------------------------
// 手動で生成したOpenGLのテクスチャを、アプリの終了時に解放する。
void ofApp::exit() {
	if (volumeTexture != 0) {
		glDeleteTextures(1, &volumeTexture);
		volumeTexture = 0;
	}
}

//--------------------------------------------------------------
// カメラの位置とは独立した画面上の目印。回転だけを反映して現在のXYZ方向を示す。
void ofApp::drawViewGizmo() {
	ofPushMatrix();
	ofPushStyle();

	// 3D表示領域の右上
	ofTranslate(
		canvasSettings.width - 60,
		canvasSettings.height + 60);

	// 画面の下向きYと3D空間の上向きYを変換してから、カメラの逆回転を適用する。
	ofScale(1, -1, 1);
	ofMultMatrix(glm::mat4_cast(
		glm::inverse(camera.getGlobalOrientation())));

	ofSetLineWidth(3);
	ofDrawAxis(40);

	ofPopStyle();
	ofPopMatrix();
}

//--------------------------------------------------------------
void ofApp::drawGuideBox() {
	guideFbo.begin();
	ofPushStyle();

	// 背景を完全に透明にする
	ofClear(0, 0, 0, 0);

	// 雲の3Dビューと同じカメラを使用する
	camera.begin(
		ofRectangle(0, 0, canvasSettings.width, canvasSettings.height));

	// スライダーから直方体の寸法を取得
	const float w = xLength;
	const float h = yLength;
	const float d = zLength;

	// 半透明の面を描画
	ofFill();
	ofEnableAlphaBlending();

	glBlendFuncSeparate(
		GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
		GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

	// +Z面（青）
	ofPushMatrix();
	ofTranslate(0, 0, d / 2);
	ofSetColor(0, 0, 255, 100);
	ofDrawRectangle(-w / 2, -h / 2, w, h);
	ofPopMatrix();

	// +X面（赤）
	ofPushMatrix();
	ofTranslate(-w / 2, 0, 0);
	ofRotateYDeg(90);
	ofSetColor(255, 0, 0, 100);
	ofDrawRectangle(-d / 2, -h / 2, d, h);
	ofPopMatrix();

	// +Y面（緑）
	ofPushMatrix();
	ofTranslate(0, -h / 2, 0);
	ofRotateXDeg(-90);
	ofSetColor(0, 255, 0, 100);
	ofDrawRectangle(-w / 2, -d / 2, w, d);
	ofPopMatrix();

	// 直方体の辺だけを描画する
	ofNoFill();
	ofSetColor(255);
	ofSetLineWidth(2.0f);

	ofDrawBox(
		0.0f, 0.0f, 0.0f,
		xLength, yLength, zLength);

	camera.end();

	ofPopStyle();
	guideFbo.end();
}

//--------------------------------------------------------------
// レイヤー4から色を取得する
// 小数座標に対応する色をバイリニア補間で取得する
ofFloatColor ofApp::sampleLayerColor(
	const ofFloatPixels & source,
	float x,
	float y) const {

	const int width = static_cast<int>(source.getWidth());
	const int height = static_cast<int>(source.getHeight());

	// 各ピクセルの中心に座標を合わせる
	x -= 0.5f;
	y -= 0.5f;

	const int x0 = static_cast<int>(std::floor(x));
	const int y0 = static_cast<int>(std::floor(y));

	const int x1 = x0 + 1;
	const int y1 = y0 + 1;

	// 左上のピクセルからの距離
	const float tx = x - x0;
	const float ty = y - y0;

	// キャンバスの外側は透明として扱う
	auto getPixel = [&](int px, int py) -> ofFloatColor {
		if (px < 0 || px >= width || py < 0 || py >= height) {

			return ofFloatColor(0, 0, 0, 0);
		}

		return source.getColor(px, py);
	};

	// 周囲4ピクセルを取得
	const auto c00 = getPixel(x0, y0);
	const auto c10 = getPixel(x1, y0);
	const auto c01 = getPixel(x0, y1);
	const auto c11 = getPixel(x1, y1);

	// 横方向に補間
	const auto top = c00.getLerped(c10, tx);
	const auto bottom = c01.getLerped(c11, tx);

	// 縦方向に補間
	return top.getLerped(bottom, ty);
}

//--------------------------------------------------------------
// 直方体の1面を正面から見た長方形の画像に変換する
ofPixels ofApp::extractGuideFace(
	const ofFloatPixels & source,
	const glm::vec3 & topLeft,
	const glm::vec3 & horizontal,
	const glm::vec3 & vertical) {

	// 出力画像のサイズ
	const int width = std::max(
		1, static_cast<int>(std::round(glm::length(horizontal))));

	const int height = std::max(
		1, static_cast<int>(std::round(glm::length(vertical))));

	// RGBA画像を作成
	ofPixels result;
	result.allocate(width, height, OF_PIXELS_RGBA);

	// drawGuideBox()と同じ描画領域
	const ofRectangle viewport(
		0, 0,
		canvasSettings.width,
		canvasSettings.height);

	for (int y = 0; y < height; ++y) {

		for (int x = 0; x < width; ++x) {

			// ピクセルの中心位置を0～1に正規化
			const float u = (x + 0.5f) / width;
			const float v = (y + 0.5f) / height;

			// 直方体表面の3D座標を求める
			const glm::vec3 worldPos = topLeft
				+ horizontal * u
				+ vertical * v;

			// 現在のカメラでキャンバス上の座標に変換
			const glm::vec3 screenPos = camera.worldToScreen(worldPos, viewport);

			// 描画範囲外は透明にする
			if (!std::isfinite(screenPos.x)
				|| !std::isfinite(screenPos.y)
				|| !std::isfinite(screenPos.z)
				|| screenPos.z < -1.0f
				|| screenPos.z > 1.0f
				|| screenPos.x < 0
				|| screenPos.x >= viewport.width
				|| screenPos.y < 0
				|| screenPos.y >= viewport.height) {

				result.setColor(x, y, ofColor(0, 0, 0, 0));
				continue;
			}

			// Layer4の対応する色を取得
			const ofFloatColor color = sampleLayerColor(
				source,
				screenPos.x,
				screenPos.y);

			// PaintCoreの乗算済みRGBをPNG用に戻す
			const float alpha = ofClamp(color.a, 0.0f, 1.0f);

			ofColor output(0, 0, 0, 0);

			if (alpha > 0.0f) {
				output.r = static_cast<unsigned char>(
					std::round(ofClamp(color.r / alpha, 0.0f, 1.0f) * 255));

				output.g = static_cast<unsigned char>(
					std::round(ofClamp(color.g / alpha, 0.0f, 1.0f) * 255));

				output.b = static_cast<unsigned char>(
					std::round(ofClamp(color.b / alpha, 0.0f, 1.0f) * 255));

				output.a = static_cast<unsigned char>(
					std::round(alpha * 255));
			}

			result.setColor(x, y, output);
		}
	}

	return result;
}

//--------------------------------------------------------------
// Layer4の画像を直方体の3面に転写する
void ofApp::exportGuideFaces() {

	auto & paint = editor.paint;

	constexpr int sourceLayerId = 4;

	// 描画途中の画像は取得しない
	if (paint.isDrawing()) {
		ofLogWarning("cloudModeling")
			<< "Finish drawing before exporting.";
		return;
	}

	// Layer4の存在確認
	if (paint.findLayerIndex(sourceLayerId) < 0) {
		ofLogWarning("cloudModeling")
			<< "Layer4 was not found.";
		return;
	}

	// 透視投影であることを確認
	if (camera.getOrtho()) {
		ofLogWarning("cloudModeling")
			<< "Perspective projection is required.";
		return;
	}

	const float w = xLength;
	const float h = yLength;
	const float d = zLength;

	// 直方体の各辺の半分
	const float hx = w * 0.5f;
	const float hy = h * 0.5f;
	const float hz = d * 0.5f;

	// 3面がすべて表側から見える位置か確認
	const glm::vec3 cameraPos = camera.getGlobalPosition();

	if (cameraPos.x >= -hx || cameraPos.y >= -hy || cameraPos.z <= hz) {

		ofLogWarning("cloudModeling")
			<< "Move the camera to the -X, -Y, +Z side.";
		return;
	}

	// Layer4のFBOから画像を取得
	const auto & canvas = paint.getLayer(sourceLayerId).canvas;

	if (!canvas.isAllocated()) {
		ofLogError("cloudModeling")
			<< "Layer4 canvas is not allocated.";
		return;
	}

	ofFloatPixels source;
	canvas.readToPixels(source);

	if (!source.isAllocated()
		|| source.getWidth() != canvasSettings.width
		|| source.getHeight() != canvasSettings.height
		|| source.getNumChannels() != 4) {

		ofLogError("cloudModeling")
			<< "Failed to read Layer4.";
		return;
	}

	// +Z面（青）
	ofPixels facePosZ = extractGuideFace(
		source,
		glm::vec3(-hx, hy, hz),
		glm::vec3(w, 0, 0),
		glm::vec3(0, -h, 0));

	// -X面（赤）
	ofPixels faceNegX = extractGuideFace(
		source,
		glm::vec3(-hx, hy, -hz),
		glm::vec3(0, 0, d),
		glm::vec3(0, -h, 0));

	// -Y面（緑）
	ofPixels faceNegY = extractGuideFace(
		source,
		glm::vec3(-hx, -hy, hz),
		glm::vec3(w, 0, 0),
		glm::vec3(0, 0, -d));

	// 補正前の画像を保存する
	const bool savedX = ofSaveImage(
		faceNegX, "face_negX.png");

	const bool savedY = ofSaveImage(
		faceNegY, "face_negY.png");

	const bool savedZ = ofSaveImage(
		facePosZ, "face_posZ.png");

	if (!savedX || !savedY || !savedZ) {
		ofLogError("cloudModeling")
			<< "Failed to export original guide faces.";
		return;
	}

	// 見切れた輪郭を補正する
	// 引数は画像、左右反転、上下反転の順
	ofPixels correctedX = restoreFaceContour(
		faceNegX, false, false);

	ofPixels correctedY = restoreFaceContour(
		faceNegY, true, true);

	ofPixels correctedZ = restoreFaceContour(
		facePosZ, true, false);

	// 3枚すべての補正に成功したか確認する
	if (!correctedX.isAllocated()
		|| !correctedY.isAllocated()
		|| !correctedZ.isAllocated()) {

		ofLogWarning("cloudModeling")
			<< "Failed to restore guide face contours. "
			<< "Corrected files were not updated.";

		return;
	}

	// リサイズ前の寸法を確認する
	ofLogNotice("cloudModeling")
		<< "Restored X: "
		<< correctedX.getWidth() << " x "
		<< correctedX.getHeight();

	ofLogNotice("cloudModeling")
		<< "Restored Y: "
		<< correctedY.getWidth() << " x "
		<< correctedY.getHeight();

	ofLogNotice("cloudModeling")
		<< "Restored Z: "
		<< correctedZ.getWidth() << " x "
		<< correctedZ.getHeight();

	// 3枚の寸法を一致させる
	alignFaceSizes(
		correctedX,
		correctedY,
		correctedZ);

	// 補正後の画像を別名で保存する
	const bool savedCorrectedX = ofSaveImage(
		correctedX, "face_negX_corrected.png");

	const bool savedCorrectedY = ofSaveImage(
		correctedY, "face_negY_corrected.png");

	const bool savedCorrectedZ = ofSaveImage(
		correctedZ, "face_posZ_corrected.png");

	if (savedCorrectedX && savedCorrectedY && savedCorrectedZ) {
		ofLogNotice("cloudModeling")
			<< "Exported six guide face images.";
	} else {
		ofLogError("cloudModeling")
			<< "Failed to export corrected guide faces.";
	}
}

//--------------------------------------------------------------
// 見切れた輪郭を点対称に複製して補完する
ofPixels ofApp::restoreFaceContour(
	ofPixels source,
	bool flipX,
	bool flipY) const {

	if (!source.isAllocated()) {
		return {};
	}

	// 見切れている辺を右辺と下辺に統一する
	// mirror()の引数は上下反転、左右反転の順
	source.mirror(flipY, flipX);

	const int width = static_cast<int>(source.getWidth());
	const int height = static_cast<int>(source.getHeight());

	// 境界点AのY座標
	int ay = 0;

	// 右辺を上から下に走査する
	while (ay < height
		&& source.getColor(width - 1, ay).a == 0) {

		++ay;
	}

	// 境界点BのX座標
	int bx = 0;

	// 下辺を左から右に走査する
	while (bx < width
		&& source.getColor(bx, height - 1).a == 0) {

		++bx;
	}

	// 境界点を取得できなかった場合や、
	// ABが横線・縦線・一点になる場合は補正できない
	if (ay >= height - 1 || bx >= width - 1) {
		ofLogWarning("cloudModeling")
			<< "Failed to find valid contour endpoints.";
		return {};
	}

	// 境界点A、Bの残りの座標
	const int ax = width - 1;
	const int by = height - 1;

	// 点対称の中心座標を2倍したもの
	const int sumX = ax + bx;
	const int sumY = ay + by;

	// 反転後の画像が元画像の範囲外に出ても収まるようにする
	ofPixels result;
	result.allocate(sumX + 1, sumY + 1, OF_PIXELS_RGBA);
	result.set(0);

	// 後で余白を削除するための外接矩形
	int minX = sumX + 1;
	int minY = sumY + 1;
	int maxX = -1;
	int maxY = -1;

	for (int y = 0; y < height; ++y) {
		for (int x = 0; x < width; ++x) {

			// 直線ABに対して右下側の画素を除外する
			const int side = (x - bx) * (by - ay)
				+ (y - by) * (ax - bx);

			if (side > 0) {
				continue;
			}

			const ofColor color = source.getColor(x, y);

			// 透明な画素は無視する
			if (color.a == 0) {
				continue;
			}

			// 線分ABの中点に対する点対称の座標
			const int mirrorX = sumX - x;
			const int mirrorY = sumY - y;

			// 境界線上で重なった場合は不透明度の高い方を採用
			if (color.a > result.getColor(x, y).a) {
				result.setColor(x, y, color);
			}

			if (color.a > result.getColor(mirrorX, mirrorY).a) {
				result.setColor(mirrorX, mirrorY, color);
			}

			// 外接矩形を更新する
			minX = std::min({ minX, x, mirrorX });
			minY = std::min({ minY, y, mirrorY });
			maxX = std::max({ maxX, x, mirrorX });
			maxY = std::max({ maxY, y, mirrorY });
		}
	}

	// 残った画素がない場合
	if (maxX < minX || maxY < minY) {
		return {};
	}

	// 雲の外接矩形に合わせて余白を削除する
	result.crop(
		minX,
		minY,
		maxX - minX + 1,
		maxY - minY + 1);

	// 元画像の向きに戻す
	result.mirror(flipY, flipX);

	return result;
}

//--------------------------------------------------------------
// 3枚の画像の寸法を共通の直方体に合わせる
void ofApp::alignFaceSizes(
	ofPixels & faceX,
	ofPixels & faceY,
	ofPixels & faceZ) const {

	const int xWidth = static_cast<int>(faceX.getWidth());
	const int xHeight = static_cast<int>(faceX.getHeight());

	const int yWidth = static_cast<int>(faceY.getWidth());
	const int yHeight = static_cast<int>(faceY.getHeight());

	const int zWidth = static_cast<int>(faceZ.getWidth());
	const int zHeight = static_cast<int>(faceZ.getHeight());

	// 各軸の寸法の不一致量
	const int diffX = std::abs(yWidth - zWidth);
	const int diffY = std::abs(xHeight - zHeight);
	const int diffZ = std::abs(xWidth - yHeight);

	// 各画像を基準にしたときの変化量
	const int costX = diffY + diffZ;
	const int costY = diffX + diffZ;
	const int costZ = diffX + diffY;

	// 補正後の直方体の各軸の長さ
	int sizeX;
	int sizeY;
	int sizeZ;

	// 2つの寸法の平均を四捨五入する
	const auto averageSize = [](int a, int b) {
		return static_cast<int>(std::round((a + b) * 0.5));
	};

	// 同点の場合はX、Y、Zの順に優先する
	if (costX <= costY && costX <= costZ) {

		// 画像Xを基準にする
		sizeX = averageSize(yWidth, zWidth);
		sizeY = xHeight;
		sizeZ = xWidth;

		ofLogNotice("cloudModeling")
			<< "Reference face: X";

	} else if (costY <= costZ) {

		// 画像Yを基準にする
		sizeX = yWidth;
		sizeY = averageSize(xHeight, zHeight);
		sizeZ = yHeight;

		ofLogNotice("cloudModeling")
			<< "Reference face: Y";

	} else {

		// 画像Zを基準にする
		sizeX = zWidth;
		sizeY = zHeight;
		sizeZ = averageSize(xWidth, yHeight);

		ofLogNotice("cloudModeling")
			<< "Reference face: Z";
	}

	// oF標準の画像リサイズ機能を使用する
	const auto resizeFace = [](
								ofPixels & pixels,
								int width,
								int height) {
		if (pixels.getWidth() == width
			&& pixels.getHeight() == height) {
			return;
		}

		ofImage image;
		image.setUseTexture(false);
		image.setFromPixels(pixels);
		image.resize(width, height);

		pixels = image.getPixels();
	};

	// 各画像の座標系に合わせてリサイズ
	resizeFace(faceX, sizeZ, sizeY);
	resizeFace(faceY, sizeX, sizeZ);
	resizeFace(faceZ, sizeX, sizeY);

	ofLogNotice("cloudModeling")
		<< "Aligned box size: "
		<< sizeX << " x "
		<< sizeY << " x "
		<< sizeZ;
}

//--------------------------------------------------------------
// Layer1単独ではZ方向に盛り上げる。Layer2も使う場合は横から見た面を土台にし、双方の画素アルファで頂点を変形する。
void ofApp::generateMesh() {
	ofLogNotice("cloudModeling") << "generating now...";
	const auto startedAt = ofGetElapsedTimeMillis();
	const int width = canvasSettings.width;
	const int height = canvasSettings.height;
	// Layer1だけで作る場合の最大半厚。両側の奥行きにはアルファの二乗を掛ける。
	const float maxHeight = 100.0f;

	if (width < 2 || height < 2) {
		ofLogError("cloudModeling") << "Mesh generation failed: invalid canvas size.";
		return;
	}

	auto & paint = editor.paint;
	constexpr int frontLayerId = 1; // +Zから見た図
	constexpr int sideLayerId = 2; // +Xから見た図

	// 背景、表示ON/OFF、レイヤー全体の表示不透明度を含まない確定画像をGPUから読み戻す。
	auto readLayer = [&](int layerId, ofFloatPixels & pixels) {
		const auto & canvas = paint.getLayer(layerId).canvas;
		if (!canvas.isAllocated()) {
			return false;
		}

		canvas.readToPixels(pixels);
		return pixels.isAllocated()
			&& pixels.getWidth() == width
			&& pixels.getHeight() == height
			&& pixels.getNumChannels() == 4;
	};

	ofFloatPixels frontPixels;
	if (paint.findLayerIndex(frontLayerId) < 0
		|| !readLayer(frontLayerId, frontPixels)) {
		ofLogError("cloudModeling") << "Mesh generation failed: cannot read Layer1.";
		return;
	}

	ofFloatPixels sidePixels;
	// Layer2が存在しても全透明なら1視点の生成を選ぶ。画像の実データで判断する。
	bool hasSideDrawing = false;
	if (paint.findLayerIndex(sideLayerId) >= 0) {
		if (!readLayer(sideLayerId, sidePixels)) {
			ofLogError("cloudModeling") << "Mesh generation failed: cannot read Layer2.";
			return;
		}

		const float * rgba = sidePixels.getData();
		for (std::size_t i = 3; i < sidePixels.size(); i += 4) {
			if (rgba[i] > 0.0f) {
				hasSideDrawing = true;
				break;
			}
		}
	}

	ofLogNotice("cloudModeling")
		<< (hasSideDrawing ? "Building mesh from Layer1 and Layer2."
						   : "Building mesh from Layer1.");

	// 画像の横方向の端点を、原点を中心にしたワールド座標の端点へ割り当てる。
	auto imageX = [width](int x) {
		return static_cast<float>(x) / (width - 1) * width - width * 0.5f;
	};

	// 画像の横一列でアルファが正の部分の両端。途中の透明な隙間は両端の計算には含まれる。
	struct RowBounds {
		bool hasDrawing = false;
		float minX = 0.0f;
		float maxX = 0.0f;
	};

	auto findRowBounds = [&](const ofFloatPixels & pixels, int y) {
		RowBounds row;
		for (int x = 0; x < width; ++x) {
			if (pixels.getColor(x, y).a <= 0.0f) {
				continue;
			}

			const float px = imageX(x);
			if (!row.hasDrawing) {
				row.minX = px;
				row.hasDrawing = true;
			}
			row.maxX = px;
		}
		return row;
	};

	std::vector<RowBounds> frontRows(height);
	std::vector<float> sideCenterZ(height, 0.0f);

	if (hasSideDrawing) {
		for (int y = 0; y < height; ++y) {
			frontRows[y] = findRowBounds(frontPixels, y);

			const auto sideRow = findRowBounds(sidePixels, y);
			if (sideRow.hasDrawing) {
				// Layer2の画像の右方向はワールド座標の-Z。
				sideCenterZ[y] = -(sideRow.minX + sideRow.maxX) * 0.5f;
			}
		}
	}

	// 頂点のワールドXを画像の列へ戻す。画素の中心からずれた位置では左右のアルファを線形補間する。
	auto sampleFrontAlpha = [&](float worldX, int y) {
		const float pixelX = ofClamp(
			(worldX + width * 0.5f) / width * (width - 1),
			0.0f,
			static_cast<float>(width - 1));

		const int x0 = static_cast<int>(pixelX);
		const int x1 = std::min(x0 + 1, width - 1);
		const float t = pixelX - x0;

		const float a0 = frontPixels.getColor(x0, y).a;
		const float a1 = frontPixels.getColor(x1, y).a;
		return ofClamp(ofLerp(a0, a1, t), 0.0f, 1.0f);
	};

	mesh.clear();
	mesh.setMode(OF_PRIMITIVE_TRIANGLES);

	// この画像の透明画素は面の穴になる。backPositionsは表面の頂点と同じ順番で裏面の頂点を保持する。
	const auto & shapePixels = hasSideDrawing ? sidePixels : frontPixels;
	std::vector<int> vertexIds(width * height, -1);
	std::vector<glm::vec3> backPositions;

	for (int y = 0; y < height; ++y) {
		const auto & row = frontRows[y];
		if (hasSideDrawing && !row.hasDrawing) {
			continue;
		}

		const float py = height * 0.5f - static_cast<float>(y) / (height - 1) * height;
		const float centerX = (row.minX + row.maxX) * 0.5f;
		const float halfWidth = (row.maxX - row.minX) * 0.5f;

		for (int x = 0; x < width; ++x) {
			const float alpha = ofClamp(shapePixels.getColor(x, y).a, 0.0f, 1.0f);
			if (alpha <= 0.0f) {
				continue; // 透明な場所には表裏とも頂点を作らない。
			}

			const float u = imageX(x);
			vertexIds[y * width + x] = static_cast<int>(mesh.getNumVertices());

			if (hasSideDrawing) {
				// 前面・背面をLayer1の行の中心に向かって同じ割合で寄せる。行全体が原点へ動くことはない。
				const float halfThickness = halfWidth * alpha;
				const float rightX = centerX + halfThickness;
				const float leftX = centerX - halfThickness;

				// 元のZはLayer2の横位置。Layer1のアルファで行の中央へ寄せる。
				const float originalZ = -u;
				const float centerZ = sideCenterZ[y];
				const float rightAlpha = sampleFrontAlpha(rightX, y);
				const float leftAlpha = sampleFrontAlpha(leftX, y);

				// Layer1のアルファは表裏それぞれのX位置から読むため、対応する2頂点のZは異なる場合がある。
				const float rightZ = ofLerp(centerZ, originalZ, rightAlpha);
				const float leftZ = ofLerp(centerZ, originalZ, leftAlpha);

				mesh.addVertex(glm::vec3(rightX, py, rightZ));
				backPositions.emplace_back(leftX, py, leftZ);
			} else {
				const float depth = maxHeight * alpha * alpha;
				mesh.addVertex(glm::vec3(u, py, depth));
				backPositions.emplace_back(u, py, -depth);
			}

			mesh.addNormal(glm::vec3(0.0f));
		}
	}

	// index = a, b, cの3頂点が存在するときだけ面を追加する
	// 同時に、面の法線を頂点へ加算する(頂点の法線の初期値は0)
	// 頂点がない場所をまたぐ三角形は作らない。外積の長さは面積に比例し、広い面ほど頂点法線に強く寄与する。
	auto addFace = [&](int a, int b, int c) {
		if (a < 0 || b < 0 || c < 0) {
			return;
		}

		mesh.addTriangle(a, b, c);

		// 外積(法線)を求める
		const glm::vec3 normal = glm::cross(
			mesh.getVertex(b) - mesh.getVertex(a),
			mesh.getVertex(c) - mesh.getVertex(a));

		mesh.setNormal(a, mesh.getNormal(a) + normal);
		mesh.setNormal(b, mesh.getNormal(b) + normal);
		mesh.setNormal(c, mesh.getNormal(c) + normal);
	};

	// 隣接する4ピクセルから、2枚の三角形を作る。
	for (int y = 0; y < height - 1; ++y) {
		for (int x = 0; x < width - 1; ++x) {
			const int a = vertexIds[y * width + x];
			const int b = vertexIds[y * width + x + 1];
			const int c = vertexIds[(y + 1) * width + x];
			const int d = vertexIds[(y + 1) * width + x + 1];

			addFace(a, c, b);
			addFace(b, c, d);
		}
	}

	// ここまでが表面
	// 裏面を作る前に表の頂点と面の数を記録
	const int frontVertexCount = static_cast<int>(mesh.getNumVertices());
	const std::size_t frontTriangleCount = mesh.getNumIndices() / 3;

	// 表の頂点iに対応する裏の頂点は i + frontVertexCount。
	for (const auto & position : backPositions) {
		mesh.addVertex(position);
		mesh.addNormal(glm::vec3(0.0f));
	}

	// 辺の使用回数と、ベクトルを保存する。
	// 辺が面の内部にあるか輪郭にあるかを判断するため
	// 二回使われていたなら二枚の面に挟まれているので輪郭じゃない
	// 辺の向きは表面の最初の三角形から覚え、別の三角形との共有判定には向きを無視したキーを使う。
	struct EdgeInfo {
		int from = 0;
		int to = 0;
		int count = 0;
	};

	std::map<std::pair<int, int>, EdgeInfo> edges;

	auto countEdge = [&](int from, int to) {
		// A→BとB→Aを同じ辺として数える
		const auto key = std::make_pair(
			std::min(from, to),
			std::max(from, to));

		auto & edge = edges[key];

		if (edge.count == 0) {
			edge.from = from;
			edge.to = to;
		}

		++edge.count;
	};

	// 表面の三角形を調べながら、裏面の三角形を追加する
	for (std::size_t i = 0; i < frontTriangleCount; ++i) {
		const int a = static_cast<int>(mesh.getIndex(i * 3));
		const int b = static_cast<int>(mesh.getIndex(i * 3 + 1));
		const int c = static_cast<int>(mesh.getIndex(i * 3 + 2));

		countEdge(a, b);
		countEdge(b, c);
		countEdge(c, a);

		// 頂点の順序を逆にして、裏側へ法線を向ける
		addFace(
			a + frontVertexCount,
			c + frontVertexCount,
			b + frontVertexCount);
	}

	// 1枚の三角形しか使ってない(countが1の)辺が、表面の境界(輪郭)
	std::size_t boundaryEdgeCount = 0;

	for (const auto & entry : edges) {
		const auto & edge = entry.second;

		if (edge.count != 1) {
			continue;
		}

		const int a = edge.from;
		const int b = edge.to;
		// 表と裏で同じ順に頂点を並べているため、表の頂点番号に表の頂点数を足して裏の対応点を得る。
		const int backA = a + frontVertexCount;
		const int backB = b + frontVertexCount;

		// 表裏それぞれの境界線の四頂点を、2枚の三角形でつなぐ
		addFace(a, backA, b);
		addFace(b, backA, backB);

		++boundaryEdgeCount;
	}

	ofLogNotice("cloudModeling")
		<< "Surface triangles: " << frontTriangleCount
		<< ", boundary edges: " << boundaryEdgeCount
		<< ", side triangles: " << boundaryEdgeCount * 2;

	// 法線を単位ベクトルに
	for (std::size_t i = 0; i < mesh.getNumVertices(); ++i) {
		const glm::vec3 normal = mesh.getNormal(i);

		mesh.setNormal(
			i,
			glm::dot(normal, normal) > 0.0f
				? glm::normalize(normal)
				: glm::vec3(0, 0, 1));
	}

	ofLogNotice("cloudModeling")
		<< "Mesh generation complete: " << mesh.getNumVertices() << " vertices, "
		<< mesh.getNumIndices() / 3 << " triangles, "
		<< ofGetElapsedTimeMillis() - startedAt << " ms.";
	if (mesh.getNumIndices() == 0) {
		ofLogWarning("cloudModeling")
			<< "No faces generated: the canvas is transparent or opaque pixels do not form triangles.";
	}
}

//--------------------------------------------------------------
// 3方向の投影を満たすボクセルを残し、A面の不透明度を保つようにB面の濃淡で密度を配分する。
void ofApp::generateVolume() {
	ofLogNotice("cloudModeling") << "Generating volume: silhouette + opacity.";

	if (!volumeShader.isLoaded()) {
		ofLogError("cloudModeling")
			<< "Volume generation failed: shader is not loaded.";
		return;
	}

	// 補正済みのPNG画像を読み込む
	auto readFace = [](const std::string & path, ofFloatPixels & pixels) {
		ofPixels image;

		if (!ofLoadImage(image, path)
			|| !image.isAllocated()
			|| image.getNumChannels() != 4) {

			ofLogError("cloudModeling")
				<< "Failed to load " << path;

			return false;
		}

		// 画像座標系をボクセル座標系に合わせる
		image.mirror(true, false);

		// 0~255の画素値を0.0~1.0に変換
		pixels = image;

		return true;
	};

	ofFloatPixels frontPixels;
	ofFloatPixels sidePixels;
	ofFloatPixels topPixels;

	if (!readFace("face_posZ_corrected.png", frontPixels)
		|| !readFace("face_negX_corrected.png", sidePixels)
		|| !readFace("face_negY_corrected.png", topPixels)) {
		return;
	}

	// 画像からボリュームの各軸の長さを取得
	const int width = static_cast<int>(frontPixels.getWidth());
	const int height = static_cast<int>(frontPixels.getHeight());
	const int depth = static_cast<int>(sidePixels.getWidth());

	// 3枚の画像の寸法の整合性を確認
	if (width < 1 || height < 1 || depth < 1
		|| sidePixels.getHeight() != frontPixels.getHeight()
		|| topPixels.getWidth() != frontPixels.getWidth()
		|| topPixels.getHeight() != sidePixels.getWidth()) {

		ofLogError("cloudModeling")
			<< "Invalid corrected face dimensions.";

		return;
	}

	ofLogNotice("cloudModeling")
		<< "Volume size: "
		<< width << " x "
		<< height << " x "
		<< depth;

	// 形の外側の透明画素を平均に混ぜない。平均値は密度の基準にする視点の選択だけに使う。
	auto averageNonzeroAlpha = [](const ofFloatPixels & pixels) {
		double sum = 0.0;
		std::size_t count = 0;
		const float * rgba = pixels.getData();

		// RGBAのAだけを読み、透明な画素は分母にも含めない。
		for (std::size_t i = 3; i < pixels.size(); i += 4) {
			const float alpha = ofClamp(rgba[i], 0.0f, 1.0f);
			if (alpha > 0.0f) {
				sum += alpha;
				++count;
			}
		}

		return count > 0 ? sum / static_cast<double>(count) : 0.0;
	};

	const double frontMeanAlpha = averageNonzeroAlpha(frontPixels);
	const double sideMeanAlpha = averageNonzeroAlpha(sidePixels);
	const double topMeanAlpha = averageNonzeroAlpha(topPixels);
	// 一番不透明度が低い面を基準にする
	// 基準の不透明度が高すぎると密度のアベレージが上がりすぎて白飛びみたいになるから
	// 同点ならインデックスが若いものをA面にする
	const double minMeanAlpha = std::min({ frontMeanAlpha, sideMeanAlpha, topMeanAlpha });
	int referenceSurface;
	if (minMeanAlpha == frontMeanAlpha) {
		referenceSurface = 0;
	} else if (minMeanAlpha == sideMeanAlpha) {
		referenceSurface = 1;
	} else {
		referenceSurface = 2;
	}

	// ボクセルの分割数
	volumeWidth = width;
	volumeHeight = height;
	volumeDepth = depth;

	// この環境のGPUやOpenGLドライバが対応している3Dテクスチャの最大解像度を取得
	GLint maxTextureSize = 0;
	glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &maxTextureSize);
	// 最大解像度を超えていないかの確認
	if (volumeWidth > maxTextureSize
		|| volumeHeight > maxTextureSize
		|| volumeDepth > maxTextureSize) {
		ofLogError("cloudModeling")
			<< "Volume generation failed: 3D texture is too large.";
		return;
	}

	volumeReady = false;

	// 密度配列の要素数。添字の積は最初にsize_tにして、整数の範囲を確保する。
	const std::size_t voxelCount = static_cast<std::size_t>(volumeWidth) * volumeHeight * volumeDepth;

	// x * y * z個の密度の配列を0.0fで初期化
	volumeDensity.assign(voxelCount, 0.0f);

	// 密度補正の結果存在するボクセルの密度が0になってもcarvingで削られたと誤解しないように
	// carving結果残ったか否かを記録
	std::vector<bool> carvedMask(voxelCount, false);

	const float depthSize = static_cast<float>(depth);

	// 残存ボクセル数
	std::size_t insideCount = 0;
	// Zが固定されたXY平面ひとつ分。全体の添字は z * sliceSize + y * volumeWidth + x。
	const std::size_t sliceSize = static_cast<std::size_t>(volumeWidth) * volumeHeight;
	// +Z, +Yから見ると横はX、+Xから見ると横はZ。
	int projectionWidth;
	int projectionHeight;
	switch (referenceSurface) {
	case 0:
		projectionWidth = volumeWidth;
		projectionHeight = volumeHeight;
		break;
	case 1:
		projectionWidth = volumeDepth;
		projectionHeight = volumeHeight;
		break;
	case 2:
		projectionWidth = volumeWidth;
		projectionHeight = volumeDepth;
		break;
	}
	const std::size_t columnCount = static_cast<std::size_t>(projectionWidth) * projectionHeight;
	// A面の各レイに残されたボクセルの個数
	// A面の画素数の配列を0で初期化
	std::vector<int> occupiedCountByColumn(columnCount, 0);

	// referenceSurfaceが0, 1, 2ならば、A面に対応するのはそれぞれLayer1、Layer2、Layer3
	// B面を作るための準備として画素と縦横比を取得
	// A面がLayer1ならLayer2を、それ以外ならLayer1をB面にする
	const ofFloatPixels * detailPixels = nullptr;
	int detailWidth;
	int detailHeight;
	switch (referenceSurface) {
	case 0:
		detailPixels = &sidePixels;
		detailWidth = volumeDepth;
		detailHeight = volumeHeight;
		break;
	case 1:
	case 2:
		detailPixels = &frontPixels;
		detailWidth = volumeWidth;
		detailHeight = volumeHeight;
		break;
	}

	// A面以外のdetailPixelsから、値をクランプして座標系を整えた不透明度だけの配列を作る
	// 一旦0.0fで初期化
	std::vector<float> detailWeight(
		static_cast<std::size_t>(detailWidth) * detailHeight, 0.0f);
	// // A面の各レイについて、Carvingで残ったボクセルに対応するB面の不透明度の総和
	// 一旦初期化
	std::vector<double> weightSumByColumn(columnCount, 0.0);

	// 側面に対応するdetailWeightにdetailPixelsの不透明度を格納
	// その際、座標系を整えて値をクランプする
	for (int y = 0; y < detailHeight; ++y) {
		const std::size_t detailRow = static_cast<std::size_t>(y) * detailWidth;

		for (int u = 0; u < detailWidth; ++u) {
			detailWeight[detailRow + u] = ofClamp(
				detailPixels->getColor(u, y).a, 0.0f, 1.0f);
		}
	}

	// 当たり判定①
	// レイヤー3のシルエット内に入っているか
	std::vector<bool> topInside(static_cast<std::size_t>(volumeDepth) * volumeWidth);

	for (int z = 0; z < volumeDepth; ++z) {
		const std::size_t topRow = static_cast<std::size_t>(z) * volumeWidth;
		for (int x = 0; x < volumeWidth; ++x) {
			topInside[topRow + x] = topPixels.getColor(x, z).a > 0.0f;
		}
	}

	// 当たり判定②
	// レイヤー1の横幅に収まっているか
	std::vector<bool> frontInside(volumeWidth);

	for (int y = 0; y < volumeHeight; ++y) {
		const std::size_t detailRow = static_cast<std::size_t>(y) * detailWidth;

		for (int x = 0; x < volumeWidth; ++x) {
			frontInside[x] = frontPixels.getColor(x, y).a > 0.0f;
		}

		for (int z = 0; z < volumeDepth; ++z){
			// 当たり判定その③
			// レイヤー2のそのピクセルは不透明度を持つか
			const bool sideInside = sidePixels.getColor(z, y).a > 0.0f;

			// 透明だったなら、この(y, z)のX方向の列を丸ごと除外
			if (!sideInside) {
				continue;
			}

			// レイヤー3の行の先頭
			const std::size_t topRow = static_cast<std::size_t>(z) * volumeWidth;
			// ボクセルの行の先頭
			const std::size_t rowOffset = static_cast<std::size_t>(z) * sliceSize + static_cast <std::size_t>(y) * volumeWidth;

			for (int x = 0; x < volumeWidth; ++x) {
				if (!frontInside[x] || !topInside[topRow + x]) {
					continue;
				}

				// この段階の1は内部の印。最終的な光学密度はCarvingを終えてから設定する。
				volumeDensity[rowOffset + x] = 1.0f;

				carvedMask[rowOffset + x] = true;

				// A面画像の横座標と縦座標
				int u;
				int v;
				// B面画像の横座標
				int detailX;

				switch (referenceSurface) {
				case 0:
					u = x;
					v = y;
					detailX = z;
					break;
				case 1:
					u = z;
					v = y;
					detailX = x;
					break;
				case 2:
					u = x;
					v = z;
					detailX = x;
					break;
				}

				// A面画像からのレイ
				// この情報に、側面/上面画像のその列内の位置を足すことでボクセルが一意に定まる
				const std::size_t columnIndex = static_cast<std::size_t>(v) * projectionWidth + u;
				// レイ上に残ったボクセルの個数
				++occupiedCountByColumn[columnIndex];

				// A面からのレイごとに、B面の不透明度を合計する
				// この値を使って、後ほど密度の配分を計算する
				weightSumByColumn[columnIndex] += detailWeight[detailRow + detailX];

				++insideCount;
			}
		}
	}

	if (insideCount > 0) {
		constexpr float maxTargetAlpha = 0.995f;

		// A面のピクセル
		const ofFloatPixels * targetPixels = nullptr;

		// A面のレイに沿ったボクセル一つの厚み
		float voxelLength;

		switch (referenceSurface) {
		case 0:
			targetPixels = &frontPixels;
			voxelLength = depthSize / volumeDepth;
			break;
		case 1:
			targetPixels = &sidePixels;
			voxelLength = static_cast<float>(width) / volumeWidth;
			break;
		case 2:
			targetPixels = &topPixels;
			voxelLength = static_cast<float>(height) / volumeHeight;
			break;
		}

		// A面のピクセルの不透明度から求められた、そのレイに必要な密度の総和(totalDensity)がある
		// そのレイにおけるB面の不透明度の総和(weightSumByColumn)がある
		// totalDensity / weightSumByColumnによって、倍率を計算する
		// 例えばtotalDensity = 10.0, weightSumByColumn = 2.0の時倍率は5倍なので、各ピクセルの不透明度を5倍したら目的の不透明度が得られる
		std::vector<double> densityPerWeightByColumn(columnCount, 0.0);

		ofLogNotice("cloudModeling")
			<< "Density reference: "
			<< referenceSurface
			<< ", mean alpha: +Z=" << frontMeanAlpha
			<< ", -X=" << sideMeanAlpha
			<< ", -Y=" << topMeanAlpha;

		for (int v = 0; v < projectionHeight; ++v) {
			const std::size_t projectionRow = static_cast<std::size_t>(v) * projectionWidth;

			for (int u = 0; u < projectionWidth; ++u) {
				const std::size_t columnIndex = projectionRow + u;
				const int count = occupiedCountByColumn[columnIndex];
				if (count == 0) {
					continue;
				}

				// A面に合わせる対象は元の画像アルファ。厳密なアルファ1に必要な密度は無限になるため上限を設ける。
				const float targetAlpha = ofClamp(
					targetPixels->getColor(u, v).a,
					0.0f, maxTargetAlpha);

				// A面の不透明度に必要な、列内の密度の合計。
				// 透過率は exp(-減衰係数 × 距離 × 密度) に従う。目標から列に必要な密度の総和を逆算する。
				// 密度の総和 = (-log(1-α) / (減衰係数×距離))
				const double totalDensity = -std::log1p(-static_cast<double>(targetAlpha)) / (static_cast<double>(volumeExtinction) * voxelLength);

				const double weightSum = weightSumByColumn[columnIndex];

				// 重みの合計で割ると、掛け戻した密度の総和が変わらない。重みがない場合は個数で割って均等に配る。
				const double divisor = weightSum > 0.0
					? weightSum
					: static_cast<double>(count);

				// 密度をA面ピクセルの不透明度に一致させるための倍率
				densityPerWeightByColumn[columnIndex] = totalDensity / divisor;
			}
		}

		for (int z = 0; z < volumeDepth; ++z) {
			const std::size_t sliceOffset = static_cast<std::size_t>(z) * sliceSize;

			for (int y = 0; y < volumeHeight; ++y) {
				const int v = referenceSurface == 2 ? z : y;
				const std::size_t voxelRow = sliceOffset + static_cast<std::size_t>(y) * volumeWidth;
				const std::size_t projectionRow = static_cast<std::size_t>(v) * projectionWidth;
				const std::size_t detailRow = static_cast<std::size_t>(y) * detailWidth;

				for (int x = 0; x < volumeWidth; ++x) {
					// 3D配列をXが連続する順序で走査する。空洞を表すゼロはそのまま残し、内部だけ配分後の密度を上書きする。
					float & density = volumeDensity[voxelRow + x];
					if (density <= 0.0f) {
						continue;
					}

					// A面の横座標
					const int u = referenceSurface == 1 ? z : x;
					// B面の横座標
					const int detailU = referenceSurface == 0 ? z : x;
					// A面上での座標
					const std::size_t columnIndex = projectionRow + u;

					// A面をもとに算出した倍率を確認
					const float weight = weightSumByColumn[columnIndex] > 0.0
						? detailWeight[detailRow + detailU]
						: 1.0f;

					// B面の不透明度に倍率をかけてボクセルの密度にする
					density = static_cast<float>(
						densityPerWeightByColumn[columnIndex] * weight);
				}
			}
		}
	}

	// 以下未確認

	if (insideCount > 0) {
		// 今回のグリッドを作成
		const cloudvolume::ProjectionGrid grid {
			volumeWidth,
			volumeHeight,
			volumeDepth,
			static_cast<double>(width) / volumeWidth,
			static_cast<double>(height) / volumeHeight,
			static_cast<double>(depthSize) / volumeDepth,
			volumeExtinction
		};

		cloudvolume::ProjectionImages targetAlpha;
		targetAlpha.front.resize(
			static_cast<std::size_t>(volumeWidth) * volumeHeight);
		targetAlpha.side.resize(
			static_cast<std::size_t>(volumeDepth) * volumeHeight);
		targetAlpha.top.resize(
			static_cast<std::size_t>(volumeDepth) * volumeWidth);

		for (int y = 0; y < volumeHeight; ++y) {

			for (int x = 0; x < volumeWidth; ++x) {
				targetAlpha.front[grid.frontIndex(x, y)] = ofClamp(
					frontPixels.getColor(x, y).a, 0.0f, 1.0f);
			}

			for (int z = 0; z < volumeDepth; ++z) {
				targetAlpha.side[grid.sideIndex(z, y)] = ofClamp(
					sidePixels.getColor(z, y).a, 0.0f, 1.0f);
			}
		}

		for (int z = 0; z < volumeDepth; ++z) {
			for (int x = 0; x < volumeWidth; ++x) {
				targetAlpha.top[grid.topIndex(x, z)] = ofClamp(
					topPixels.getColor(x, z).a, 0.0f, 1.0f);
			}
		}

		cloudvolume::VolumeOptimizationOptions options;
		const auto optimizationStartedAt = ofGetElapsedTimeMillis();

		ofLogNotice("cloudModeling")
			<< "Optimizing volume density. Reference A: Layer"
			<< referenceSurface + 1;

		const auto logProgress = [](
									 const cloudvolume::VolumeOptimizationProgress & progress) {
			ofLogNotice("cloudModeling")
				<< "Iteration " << progress.iteration
				<< ", MSE Layer1=" << progress.frontMse
				<< ", MSE Layer2=" << progress.sideMse
				<< ", MSE Layer3=" << progress.topMse
				<< ", total=" << progress.totalMse()
				<< ", step=" << progress.stepSize;
		};

		const auto result = cloudvolume::optimizeVolumeDensity(
			grid, targetAlpha, carvedMask, volumeDensity, options, logProgress);

		ofLogNotice("cloudModeling")
			<< "Optimization finished: " << result.iteration
			<< " accepted iterations, MSE Layer1=" << result.frontMse
			<< ", MSE Layer2=" << result.sideMse
			<< ", MSE Layer3=" << result.topMse
			<< ", total=" << result.totalMse()
			<< ", " << ofGetElapsedTimeMillis() - optimizationStartedAt
			<< " ms.";
	}

	// レイのサンプリング間隔
	// ボクセルの辺の中で最も短いものの半分を、基本のサンプリング間隔にする
	volumeStep = 0.5f * std::min({ static_cast<float>(width) / volumeWidth, static_cast<float>(height) / volumeHeight, depthSize / volumeDepth });

	// OpenGLにはテクスチャユニットという窓口のような概念がある
	// テクスチャユニットにはテクスチャがバインドできる(そのテクスチャの編集窓口開通)
	// 基本的にテクスチャはテクスチャユニットにバインドして編集する
	// 現在のテクスチャユニットの状態を保存する

	// 以前のアクティブなユニットの保存
	GLint previousActiveTexture = 0;
	// 今回使うユニットが現在バインドしているテクスチャの保存
	GLint previousTexture = 0;

	glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActiveTexture);
	glActiveTexture(GL_TEXTURE0);
	glGetIntegerv(GL_TEXTURE_BINDING_3D, &previousTexture);

	if (volumeTexture == 0) {
		// テクスチャID割り当て
		glGenTextures(1, &volumeTexture);
	}

	// glActiveTexture(GL_TEXTURE0);によってアクティブになったTEXTURE0に今回のテクスチャをバインド
	glBindTexture(GL_TEXTURE_3D, volumeTexture);

	// まずは補完せず、0または1の密度をそのまま参照する
	// 現在はGL_LINEARを使う。表示時は補正後の浮動小数の密度を近隣ボクセル間で補間して参照する。
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

	// 現在の画像読み取り時のアライメントを保存
	GLint previousUnpackAlignment = 0;
	glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousUnpackAlignment);

	ofLogNotice("cloudModeling")
		<< "GL_UNPACK_ALIGNMENT: "
		<< previousUnpackAlignment;

	// 密度配列はfloat型が隙間なく並んでいる
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

	// 密度の並びをX・Y・Zの順でGPUへ渡す。密度補正の値は1を超え得るため、浮動小数の形式で保持する。
	glTexImage3D(
		GL_TEXTURE_3D,
		0,
		GL_LUMINANCE32F_ARB,
		volumeWidth,
		volumeHeight,
		volumeDepth,
		0,
		GL_LUMINANCE,
		GL_FLOAT,
		volumeDensity.data());

	// 元のアライメントに戻す
	glPixelStorei(GL_UNPACK_ALIGNMENT, previousUnpackAlignment);

	// 3Dテクスチャのwidthを記録
	// ちゃんとテクスチャが生成されたかを確認するために使う
	GLint uploadedWidth = 0;
	glGetTexLevelParameteriv(
		GL_TEXTURE_3D, 0, GL_TEXTURE_WIDTH, &uploadedWidth);

	glBindTexture(GL_TEXTURE_3D, previousTexture);
	glActiveTexture(previousActiveTexture);

	// ここでちゃんとテクスチャが生成されたかを確認する
	if (uploadedWidth != volumeWidth) {
		ofLogError("cloudModeling")
			<< "Volume generation failed: texture upload failed.";
		return;
	}

	volumeReady = true;
	showVolume = true;

	ofLogNotice("cloudModeling")
		<< "Volume generation complete: ";

	if (insideCount == 0) {
		ofLogWarning("cloudModeling")
			<< "No occupied voxels. The image is empty or too thin "
			<< "for the current voxel resolution.";
	}
}

//--------------------------------------------------------------
// 確定した密度テクスチャを使い、現在のカメラの各画素に対してボリュームを計算する。
void ofApp::drawVolume() {
	if (!volumeReady || !volumeShader.isLoaded()) {
		return;
	}

	// camera.begin()後の実際の行列を使う。
	// FBO描画に伴う向きの補正も含まれる。
	const auto renderer = ofGetGLRenderer();
	// 現在の射影行列(ビュー空間をクリップ空間に変換するための行列)を取得
	const glm::mat4 projection = renderer->getCurrentMatrix(OF_MATRIX_PROJECTION);
	// 現在のビュー行列(ワールド空間からビュー空間に変換するための行列)を取得
	const glm::mat4 view = renderer->getCurrentMatrix(OF_MATRIX_MODELVIEW);
	// 上記2つをかけたものの逆行列
	const glm::mat4 inverseViewProjection = glm::inverse(projection * view);

	// 以下五行はgenerateVolume()と同じ現状保存処理
	GLint previousActiveTexture = 0;
	GLint previousTexture = 0;
	glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActiveTexture);
	glActiveTexture(GL_TEXTURE0);
	glGetIntegerv(GL_TEXTURE_BINDING_3D, &previousTexture);

	ofPushStyle();
	// 既存のオブジェクトの深度に影響されてダミー矩形が破棄されないように
	ofDisableDepthTest();
	ofDisableLighting();
	ofDisableAlphaBlending();
	ofFill();
	ofSetRectMode(OF_RECTMODE_CORNER);
	ofSetColor(255);

	const ofFloatColor background(editor.paint.getBackground());

	volumeShader.begin();

	// 使用するテクスチャとそのユニットの番号を送信
	// .fragにユニット0にバインドされているテクスチャを参照させる
	volumeShader.setUniformTexture(
		"densityTexture",
		GL_TEXTURE_3D,
		volumeTexture,
		0);

	// 逆関数を送信
	// 4*4の浮動小数点行列
	volumeShader.setUniformMatrix4f(
		"inverseViewProjection",
		inverseViewProjection);

	// 密度場が存在する直方体の各軸の半分の長さ
	const float halfWidth = volumeWidth * 0.5f;
	const float halfHeight = volumeHeight * 0.5f;
	const float halfDepth = volumeDepth * 0.5f;

	volumeShader.setUniform3f(
		"boxMin", -halfWidth, -halfHeight, -halfDepth);

	volumeShader.setUniform3f(
		"boxMax", halfWidth, halfHeight, halfDepth);

	// レイのサンプリング間隔
	volumeShader.setUniform1f("stepSize", volumeStep);
	// 光の減衰の強さ
	volumeShader.setUniform1f("extinction", volumeExtinction);

	volumeShader.setUniform3f(
		"backgroundColor",
		background.r * 0.8f,
		background.g * 0.8f,
		background.b * 0.8f);

	// 頂点シェーダーが、この矩形を画面全体へ描く。
	// 実ジオメトリの雲を描く呼び出しではない。画面全体でレイを処理するための矩形を1枚描く。
	ofDrawRectangle(-1.0f, -1.0f, 2.0f, 2.0f);

	volumeShader.end();

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_3D, previousTexture);
	glActiveTexture(previousActiveTexture);

	ofPopStyle();
}
