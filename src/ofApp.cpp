#include "ofApp.h"

#include <algorithm>
#include <map>
#include <utility>

//--------------------------------------------------------------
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
	layout.layerAreaPosition = {
		uiX,
		overlayOpacity.getPosition().y + overlayOpacity.getHeight() + 12.0f
	};

	layout.visibleLayerRows = 3;
	layout.backgroundWidth = backgroundWidth;

	layout.addLayerButtonSize = { 256.0f, 24.0f };
	layout.deleteLayerButtonSize = { 256.0f, 24.0f };
	layout.layerRowSize = { 256.0f, 22.0f };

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

	editor.paint.engine.brush.setImageStamp(cloudStamp);

	// ここまでがペイントソフト

	camera.setDistance(initialCameraDistance);
	camera.setControlArea(ofRectangle(
		0, canvasSettings.height,
		canvasSettings.width, canvasSettings.height));
	light.setPointLight();
	light.setPosition(-250, 300, 350);

	ofFbo::Settings s3D;
	s3D.width = canvasSettings.width;
	s3D.height = canvasSettings.height;
	s3D.useDepth = true;

	fbo3D.allocate(s3D);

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
void ofApp::update() {
}

//--------------------------------------------------------------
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

	camera.begin(
		ofRectangle(0, 0, canvasSettings.width, canvasSettings.height));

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
void ofApp::keyPressed(int key) {
	const bool ctrl = ofGetKeyPressed(OF_KEY_CONTROL);
	const bool shift = ofGetKeyPressed(OF_KEY_SHIFT);
	const int axis = (key == 'x' || key == 'X') ? 0
		: (key == 'y' || key == 'Y') ? 1
		: (key == 'z' || key == 'Z') ? 2 : -1;

	if (!ctrl && !ofGetKeyPressed(OF_KEY_ALT) && axis >= 0) {
		// キーを押し続けたときのリピートで表裏が連続反転しないようにする。
		if (!axisKeyDown[axis]) {
			axisKeyDown[axis] = true;
			snapCameraToAxis(axis);
		}
		return;
	}

	const bool isM = key == 'm' || key == 'M' || key == 13;
	const bool isV = key == 'v' || key == 'V' || key == 22;

	if (ctrl && (isM || isV)) {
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
void ofApp::keyReleased(int key) {
	if (key == 'x' || key == 'X') axisKeyDown[0] = false;
	if (key == 'y' || key == 'Y') axisKeyDown[1] = false;
	if (key == 'z' || key == 'Z') axisKeyDown[2] = false;
}

//--------------------------------------------------------------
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

	const glm::vec3 up = axis == 1
		? glm::vec3(0, 0, -direction.y)
		: glm::vec3(0, 1, 0);
	camera.lookAt(target, up);
	camera.setDistance(distance);
	camera.enableOrtho();
}

//--------------------------------------------------------------
void ofApp::mouseMoved(int x, int y) {
}

//--------------------------------------------------------------
void ofApp::mouseDragged(int x, int y, int button) {
	if (button == cameraDragButton && camera.getOrtho()) {
		// 3D領域で始まったドラッグだけ、通常の透視投影へ戻す。
		camera.disableOrtho();
		camera.setScale(1.0f);
	}
	editor.mouseDragged(x, y, button);
}

//--------------------------------------------------------------
void ofApp::mousePressed(int x, int y, int button) {
	if (camera.getControlArea().inside(x, y)) {
		cameraDragButton = button;
	}

	if (button != OF_MOUSE_BUTTON_LEFT
		|| editor.paint.isDrawing()) {
		return;
	}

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
void ofApp::mouseReleased(int x, int y, int button) {
	if (button == cameraDragButton) {
		cameraDragButton = -1;
	}
	editor.mouseReleased(x, y, button);
}

//--------------------------------------------------------------
void ofApp::mouseEntered(int x, int y) {
}

//--------------------------------------------------------------
void ofApp::mouseExited(int x, int y) {
}

//--------------------------------------------------------------
void ofApp::windowResized(int w, int h) {
}

//--------------------------------------------------------------
void ofApp::gotMessage(ofMessage msg) {
}

//--------------------------------------------------------------
void ofApp::dragEvent(ofDragInfo dragInfo) {
}

//--------------------------------------------------------------
void ofApp::mouseScrolled(
	int x, int y, float scrollX, float scrollY) {
	editor.mouseScrolled(scrollY);
}

//--------------------------------------------------------------
void ofApp::exit() {
	if (volumeTexture != 0) {
		glDeleteTextures(1, &volumeTexture);
		volumeTexture = 0;
	}
}

//--------------------------------------------------------------
void ofApp::drawViewGizmo() {
	ofPushMatrix();
	ofPushStyle();

	// 3D表示領域の右上
	ofTranslate(
		canvasSettings.width - 60,
		canvasSettings.height + 60);

	ofScale(1, -1, 1);
	ofMultMatrix(glm::mat4_cast(
		glm::inverse(camera.getGlobalOrientation())));

	ofSetLineWidth(3);
	ofDrawAxis(40);

	ofPopStyle();
	ofPopMatrix();
}

//--------------------------------------------------------------
void ofApp::generateMesh() {
	ofLogNotice("cloudModeling") << "generating now...";
	const auto startedAt = ofGetElapsedTimeMillis();
	const int width = canvasSettings.width;
	const int height = canvasSettings.height;
	const float maxHeight = 100.0f;

	if (width < 2 || height < 2) {
		ofLogError("cloudModeling") << "Mesh generation failed: invalid canvas size.";
		return;
	}

	auto & paint = editor.paint;
	constexpr int frontLayerId = 1; // +Zから見た図
	constexpr int sideLayerId = 2; // +Xから見た図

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

	auto imageX = [width](int x) {
		return static_cast<float>(x) / (width - 1) * width - width * 0.5f;
	};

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
				const float halfThickness = halfWidth * alpha;
				const float rightX = centerX + halfThickness;
				const float leftX = centerX - halfThickness;

				// 元のZはLayer2の横位置。Layer1のアルファで行の中央へ寄せる。
				const float originalZ = -u;
				const float centerZ = sideCenterZ[y];
				const float rightAlpha = sampleFrontAlpha(rightX, y);
				const float leftAlpha = sampleFrontAlpha(leftX, y);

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

	const std::size_t voxelCount = static_cast<std::size_t>(volumeWidth) * volumeHeight * volumeDepth;

	// x * y * z個の密度の配列を0.0fで初期化
	volumeDensity.assign(voxelCount, 0.0f);

	const float depthSize = static_cast<float>(width);
	std::size_t insideCount = 0;
	constexpr float noiseScale = 0.025f;
	constexpr float noiseStrength = 0.45f;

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

		float frontCenter = 0.0f;
		float frontHalfWidth = 0.0f;
		float sideCenter = 0.0f;
		float sideHalfWidth = 0.0f;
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

					if (distanceX > allowedHalfWidthX || distanceZ > allowedHalfWidthZ) {
						continue;
					}
				}

				const float noise = ofNoise(
					(x + 0.5f) * noiseScale,
					(y + 0.5f) * noiseScale,
					distanceFromRight * noiseScale);

				volumeDensity[rowOffset + x] = ofLerp(1.0f, noise, noiseStrength);
				++insideCount;
			}
		}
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
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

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
	ofDrawRectangle(-1.0f, -1.0f, 2.0f, 2.0f);

	volumeShader.end();

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_3D, previousTexture);
	glActiveTexture(previousActiveTexture);

	ofPopStyle();
}
