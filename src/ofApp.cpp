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
	const float uiX = editor.paint.canvasWidth + 8.0f;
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
		uiX,
		layout.layerAreaBottom() + 16.0f
	};

	editor.paint.setBackground(ofColor(50, 50, 50));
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
			editor.paint.canvasHeight + 30);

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

	ofPushStyle();
	ofSetColor(255);
	fbo3D.draw(0, canvasSettings.height, canvasSettings.width, canvasSettings.height);

	// 同じ3D画像をキャンバス上にも重ねる（ペイント画像には含めない）。
	if (overlayOpacity > 0.0f) {
		ofEnableAlphaBlending();
		ofSetColor(255, 255, 255, 255.0f * static_cast<float>(overlayOpacity));
		fbo3D.draw(0, 0, canvasSettings.width, canvasSettings.height);
	}
	ofPopStyle();

	drawViewGizmo();
	overlayOpacity.draw();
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

	if (ctrl && (isM || isV)) {
		// 生成には確定画像を使うため、プレビュー中のストロークがある場合は開始しない。
		if (editor.paint.isDrawing()) {
			ofLogWarning("cloudModeling")
				<< "Generation skipped: stroke in progress.";
			return;
		}

		if (isV && shift) {
			generateVolume(true); // Ctrl+Shift+V
		} else if (isM) {
			generateMesh(); // Ctrl+M
			showVolume = false;
		} else {
			generateVolume(false); // Ctrl+V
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
		&& x < editor.paint.canvasWidth
		&& y < editor.paint.canvasHeight;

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
// ウィンドウにカーソルが入ったときの追加動作はない。
void ofApp::mouseEntered(int x, int y) {
}

//--------------------------------------------------------------
// ウィンドウからカーソルが出たときの追加動作はない。
void ofApp::mouseExited(int x, int y) {
}

//--------------------------------------------------------------
// 現在のキャンバス・3D表示とUIの寸法はsetupで決める。ウィンドウ変更で再配置しない。
void ofApp::windowResized(int w, int h) {
}

//--------------------------------------------------------------
// openFrameworksのメッセージを受ける入口。現在はアプリ独自のメッセージ処理を使っていない。
void ofApp::gotMessage(ofMessage msg) {
}

//--------------------------------------------------------------
// ファイルをドロップしたときの入口。現在は画像の読み込みをここには割り当てていない。
void ofApp::dragEvent(ofDragInfo dragInfo) {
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
// 2方向の投影を満たすボクセルを残し、基準面の不透明度を保つように反対面の濃淡で密度を配分する。
void ofApp::generateVolume(bool useOpacity) {
	ofLogNotice("cloudModeling")
		<< (useOpacity
				   ? "Generating volume: silhouette + opacity."
				   : "Generating volume: silhouette only.");

	if (!volumeShader.isLoaded()) {
		ofLogError("cloudModeling")
			<< "Volume generation failed: shader is not loaded.";
		return;
	}

	const int width = canvasSettings.width;
	const int height = canvasSettings.height;

	if (width < 2 || height < 2) {
		ofLogError("cloudModeling") << "Volume generation failed: invalid canvas size.";
		return;
	}

	auto & paint = editor.paint;
	constexpr int frontLayerId = 1; // +Zから見た図
	constexpr int sideLayerId = 2; // +Xから見た図

	auto readLayer = [&](int layerId, ofFloatPixels & pixels) {
		if (paint.findLayerIndex(layerId) < 0) {
			return false;
		}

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
	ofFloatPixels sidePixels;
	if (!readLayer(frontLayerId, frontPixels)
		|| !readLayer(sideLayerId, sidePixels)) {
		ofLogError("cloudModeling")
			<< "Volume generation requires both Layer1 and Layer2.";
		return;
	}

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
	// 同点ならLayer1をA面にする。trueならX,Yを固定してZ方向の密度を補正する。
	const bool matchFront = frontMeanAlpha <= sideMeanAlpha;

	volumeWidth = width;
	volumeHeight = height;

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

	std::vector<bool> carvedMask(voxelCount, false);

	const float depthSize = static_cast<float>(width);
	std::size_t insideCount = 0;
	// Zが固定されたXY平面ひとつ分。全体の添字は z * sliceSize + y * volumeWidth + x。
	const std::size_t sliceSize = static_cast<std::size_t>(volumeWidth) * volumeHeight;
	// +Zから見ると横はX、+Xから見ると横はZ。
	const int projectionWidth = matchFront ? volumeWidth : volumeDepth;
	const std::size_t columnCount = static_cast<std::size_t>(projectionWidth) * volumeHeight;
	// A面の1画素から伸びるレイごとに、Carvingで残るボクセルを数える。
	std::vector<int> occupiedCountByColumn(columnCount, 0);

	// Carvingと密度補正で、同じZを同じLayer2の画素に対応させる。
	std::vector<int> sidePixelX(volumeDepth);
	for (int z = 0; z < volumeDepth; ++z) {
		const float distanceFromRight = (z + 0.5f) * depthSize / volumeDepth;
		sidePixelX[z] = width - 1 - static_cast<int>(distanceFromRight);
	}

	// matchFrontがtrueならAはLayer1、BはLayer2。
	// A面の反対側のレイヤーをBとし、Bの画素アルファを各ボクセルに配る密度の重みにする。
	const auto & detailPixels = matchFront ? sidePixels : frontPixels;
	const int detailWidth = matchFront ? volumeDepth : volumeWidth;

	std::vector<float> detailWeight(
		static_cast<std::size_t>(detailWidth) * volumeHeight, 0.0f);
	// A面の同じレイに乗るボクセルでも、B面に投影される位置は異なる。残った位置の重みだけを合計する。
	std::vector<double> weightSumByColumn(columnCount, 0.0);

	for (int y = 0; y < volumeHeight; ++y) {
		const int imageY = height - 1 - y;
		const std::size_t detailRow = static_cast<std::size_t>(y) * detailWidth;

		for (int u = 0; u < detailWidth; ++u) {
			const int imageX = matchFront ? sidePixelX[u] : u;
			detailWeight[detailRow + u] = ofClamp(
				detailPixels.getColor(imageX, imageY).a, 0.0f, 1.0f);
		}
	}

	// 左端、右端の次の位置、行内で最大のアルファ。左右端の差がピクセル単位の幅になる。
	struct RowSpan {
		int first;
		int end; // 最後に描かれた画素の右端
		float maxAlpha;
	};

	auto findRowSpan = [width](const ofFloatPixels & pixels, int imageY) {
		RowSpan span { width, width, 0.0f };

		for (int x = 0; x < width; ++x) {
			const float alpha = ofClamp(
				pixels.getColor(x, imageY).a, 0.0f, 1.0f);
			if (alpha <= 0.0f) {
				continue;
			}

			span.first = std::min(span.first, x);
			span.end = x + 1;
			span.maxAlpha = std::max(span.maxAlpha, alpha);
		}

		return span;
	};

	std::vector<float> frontAlpha(volumeWidth);

	for (int y = 0; y < volumeHeight; ++y) {
		const int imageY = height - 1 - y;

		const std::size_t detailRow = static_cast<std::size_t>(y) * detailWidth;

		float frontCenter = 0.0f;
		float frontHalfWidth = 0.0f;
		float sideCenter = 0.0f;
		float sideHalfWidth = 0.0f;
		// Ctrl+Shift+Vではその高さの最濃画素を幅100%の基準にする。通常のCtrl+Vではアルファの正負だけを使う。
		float frontAlphaReference = 1.0f;
		float sideAlphaReference = 1.0f;

		if (useOpacity) {
			const auto frontSpan = findRowSpan(frontPixels, imageY);
			const auto sideSpan = findRowSpan(sidePixels, imageY);
			if (frontSpan.first == frontSpan.end || sideSpan.first == sideSpan.end) {
				continue;
			}

			frontAlphaReference = frontSpan.maxAlpha;
			sideAlphaReference = sideSpan.maxAlpha;

			frontCenter = (frontSpan.first + frontSpan.end) * 0.5f;
			frontHalfWidth = (frontSpan.end - frontSpan.first) * 0.5f;
			sideCenter = (sideSpan.first + sideSpan.end) * 0.5f;
			sideHalfWidth = (sideSpan.end - sideSpan.first) * 0.5f;
		}

		for (int x = 0; x < volumeWidth; ++x) {
			// 最も濃い画素を幅を100%残す基準にするためにfrontAlphaReferenceで割る
			frontAlpha[x] = ofClamp(frontPixels.getColor(x, imageY).a, 0.0f, 1.0f) / frontAlphaReference;
		}

		for (int z = 0; z < volumeDepth; ++z) {
			// +Zに進むほど、Layer2の画像上では左に進む。
			const float distanceFromRight = (z + 0.5f) * depthSize / volumeDepth;
			const int sideX = width - 1 - static_cast<int>(distanceFromRight);
			const float sideAlpha = ofClamp(sidePixels.getColor(sideX, imageY).a, 0.0f, 1.0f);
			// 側面図で透明なら、このY・Zに対応するX方向の列はすべて削る。
			if (sideAlpha <= 0.0f) {
				continue;
			}

			// 両方とも画像の横座標で距離を測る。単位はピクセル。
			const float sideU = depthSize - distanceFromRight;
			const float distanceZ = std::abs(sideU - sideCenter);
			// 最も濃い画素を幅を100%残す基準にするためにfrontAlphaReferenceで割る
			const float allowedHalfWidthX = frontHalfWidth * (sideAlpha / sideAlphaReference);

			const std::size_t rowOffset = (static_cast<std::size_t>(z) * volumeHeight + y) * volumeWidth;

			for (int x = 0; x < volumeWidth; ++x) {
				const float alpha = frontAlpha[x];
				if (alpha <= 0.0f) {
					continue;
				}

				if (useOpacity) {
					const float distanceX = std::abs((x + 0.5f) - frontCenter);
					const float allowedHalfWidthZ = sideHalfWidth * alpha;

					// 前面図のアルファはZ方向の範囲を、側面図のアルファはX方向の範囲を決める。両方に入る位置だけを残す。
					if (distanceX > allowedHalfWidthX || distanceZ > allowedHalfWidthZ) {
						continue;
					}
				}

				// この段階の1は内部の印。最終的な光学密度はCarvingを終えてから設定する。
				volumeDensity[rowOffset + x] = 1.0f;

				carvedMask[rowOffset + x] = true;

				const int u = matchFront ? x : z;
				const std::size_t columnIndex = static_cast<std::size_t>(y) * projectionWidth + u;
				++occupiedCountByColumn[columnIndex];
				const int detailU = matchFront ? z : x;
				weightSumByColumn[columnIndex] += detailWeight[detailRow + detailU];
				++insideCount;
			}
		}
	}

	if (insideCount > 0) {
		constexpr float maxTargetAlpha = 0.995f;

		const auto & targetPixels = matchFront ? frontPixels : sidePixels;
		// A面のレイに沿ったボクセルひとつの厚み。X方向とZ方向で格子の分割数が違う場合も対応する。
		const float voxelLength = matchFront
			? depthSize / volumeDepth
			: static_cast<float>(width) / volumeWidth;

		std::vector<double> densityPerWeightByColumn(columnCount, 0.0);

		ofLogNotice("cloudModeling")
			<< "Density reference: "
			<< (matchFront ? "Layer1 (+Z)" : "Layer2 (+X)")
			<< ", mean alpha: Layer1=" << frontMeanAlpha
			<< ", Layer2=" << sideMeanAlpha;

		for (int y = 0; y < volumeHeight; ++y) {
			const int imageY = height - 1 - y;
			const std::size_t projectionRow = static_cast<std::size_t>(y) * projectionWidth;

			for (int u = 0; u < projectionWidth; ++u) {
				const std::size_t columnIndex = projectionRow + u;
				const int count = occupiedCountByColumn[columnIndex];
				if (count == 0) {
					continue;
				}

				const int imageX = matchFront ? u : sidePixelX[u];
				// A面に合わせる対象は元の画像アルファ。厳密なアルファ1に必要な密度は無限になるため上限を設ける。
				const float targetAlpha = ofClamp(
					targetPixels.getColor(imageX, imageY).a,
					0.0f, maxTargetAlpha);
				const float occupiedLength = count * voxelLength;

				// A面の不透明度に必要な、列内の密度の合計。
				// 透過率は exp(-減衰係数 × 距離 × 密度) に従う。目標から列に必要な密度の総和を逆算する。
				const double totalDensity = -std::log1p(-static_cast<double>(targetAlpha))
					/ (static_cast<double>(volumeExtinction) * voxelLength);

				const double weightSum = weightSumByColumn[columnIndex];
				// 重みの合計で割ると、掛け戻した密度の総和が変わらない。重みがない場合は個数で割って均等に配る。
				const double divisor = weightSum > 0.0
					? weightSum
					: static_cast<double>(count);

				densityPerWeightByColumn[columnIndex] = totalDensity / divisor;
			}
		}

		for (int z = 0; z < volumeDepth; ++z) {
			const std::size_t sliceOffset = static_cast<std::size_t>(z) * sliceSize;

			for (int y = 0; y < volumeHeight; ++y) {
				const std::size_t voxelRow = sliceOffset + static_cast<std::size_t>(y) * volumeWidth;
				const std::size_t projectionRow = static_cast<std::size_t>(y) * projectionWidth;
				const std::size_t detailRow = static_cast<std::size_t>(y) * detailWidth;

				for (int x = 0; x < volumeWidth; ++x) {
					// 3D配列をXが連続する順序で走査する。空洞を表すゼロはそのまま残し、内部だけ配分後の密度を上書きする。
					float & density = volumeDensity[voxelRow + x];
					if (density <= 0.0f) {
						continue;
					}

					const int u = matchFront ? x : z;
					const int detailU = matchFront ? z : x;
					const std::size_t columnIndex = projectionRow + u;

					const float weight = weightSumByColumn[columnIndex] > 0.0
						? detailWeight[detailRow + detailU]
						: 1.0f;

					density = static_cast<float>(
						densityPerWeightByColumn[columnIndex] * weight);
				}
			}
		}
	}

	if (insideCount > 0) {
		const cloudvolume::ProjectionGrid grid {
			volumeWidth,
			volumeHeight,
			volumeDepth,
			static_cast<double>(width) / volumeWidth,
			static_cast<double>(depthSize) / volumeDepth,
			volumeExtinction
		};

		cloudvolume::ProjectionImages targetAlpha;
		targetAlpha.front.resize(
			static_cast<std::size_t>(volumeWidth) * volumeHeight);
		targetAlpha.side.resize(
			static_cast<std::size_t>(volumeDepth) * volumeHeight);

		for (int y = 0; y < volumeHeight; ++y) {
			const int imageY = height - 1 - y;

			for (int x = 0; x < volumeWidth; ++x) {
				targetAlpha.front[grid.frontIndex(x, y)] = ofClamp(
					frontPixels.getColor(x, imageY).a, 0.0f, 1.0f);
			}

			for (int z = 0; z < volumeDepth; ++z) {
				targetAlpha.side[grid.sideIndex(z, y)] = ofClamp(
					sidePixels.getColor(sidePixelX[z], imageY).a, 0.0f, 1.0f);
			}
		}

		cloudvolume::VolumeOptimizationOptions options;
		const auto optimizationStartedAt = ofGetElapsedTimeMillis();

		ofLogNotice("cloudModeling")
			<< "Optimizing volume density. Reference A: "
			<< (matchFront ? "Layer1 (+Z)" : "Layer2 (+X)");

		const auto logProgress = [matchFront](
									 const cloudvolume::VolumeOptimizationProgress & progress) {
			const double mseA = matchFront ? progress.frontMse : progress.sideMse;
			const double mseB = matchFront ? progress.sideMse : progress.frontMse;

			ofLogNotice("cloudModeling")
				<< "Iteration " << progress.iteration
				<< ", MSE A=" << mseA
				<< ", MSE B=" << mseB
				<< ", total=" << progress.totalMse()
				<< ", step=" << progress.stepSize;
		};

		const auto result = cloudvolume::optimizeVolumeDensity(
			grid, targetAlpha, carvedMask, volumeDensity, options, logProgress);

		const double finalMseA = matchFront ? result.frontMse : result.sideMse;
		const double finalMseB = matchFront ? result.sideMse : result.frontMse;

		ofLogNotice("cloudModeling")
			<< "Optimization finished: " << result.iteration
			<< " accepted iterations, MSE A=" << finalMseA
			<< ", MSE B=" << finalMseB
			<< ", total=" << result.totalMse()
			<< ", " << ofGetElapsedTimeMillis() - optimizationStartedAt << " ms.";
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

	// 密度場が存在する範囲
	// テクスチャが覆うワールド座標の端を指定する。XとZはキャンバス幅、Yはキャンバス高さに対応する。
	const float halfWidth = canvasSettings.width * 0.5f;
	const float halfHeight = canvasSettings.height * 0.5f;

	volumeShader.setUniform3f(
		"boxMin", -halfWidth, -halfHeight, -halfWidth);
	volumeShader.setUniform3f(
		"boxMax", halfWidth, halfHeight, halfWidth);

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
