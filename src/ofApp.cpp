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
	const float uiWidth = 170.0f;

	paintcoreui::PaintEditorLayout layout;

	// カラーピッカーは従来と同じ位置。
	layout.colorPickerPosition = { uiX, 20.0f };

	// カラーピッカーとHueスライダーの下。
	layout.brushPanelPosition = { uiX, 324.0f };

	// Brushパネルの下。
	// 追加・削除ボタンと、その下の一覧をまとめて配置する。
	layout.layerAreaPosition = {
		uiX,
		500.0f
	};
	// 背景ピッカー展開時の下端を998pxに収める。
	layout.visibleLayerRows = 3;
	layout.backgroundWidth = uiWidth;

	// レイヤー操作ボタン68px + 一覧(1行24px)の下に16px空ける。
	layout.backgroundButtonPosition = {
		layout.layerAreaPosition.x,
		layout.layerAreaPosition.y
			+ 68.0f + 24.0f * layout.visibleLayerRows + 16.0f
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

	camera.setPosition(0, 0, 600);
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

	ofClear(0, 0, 0, 0);

	camera.begin(
		ofRectangle(0, 0, canvasSettings.width, canvasSettings.height));
	ofEnableDepthTest();
	ofEnableLighting();
	light.enable();

	ofSetColor(220);
	mesh.drawFaces();

	light.disable();
	ofDisableLighting();
	ofDisableDepthTest();
	camera.end();

	ofPopStyle();
	fbo3D.end();


	ofPushStyle();
	ofSetColor(255);
	fbo3D.draw(0, canvasSettings.height, canvasSettings.width, canvasSettings.height);
	ofPopStyle();
}

//--------------------------------------------------------------
void ofApp::keyPressed(int key) {
	const bool isM = key == 'm' || key == 'M' || key == 13;

	if (ofGetKeyPressed(OF_KEY_CONTROL) && isM) {
		if (!editor.paint.isDrawing()) {
			generateMesh();
		} else {
			ofLogWarning("cloudModeling") << "Mesh generation skipped: stroke in progress.";
		}
		return;
	}

	editor.keyPressed(key);
}

//--------------------------------------------------------------
void ofApp::keyReleased(int key) {
}

//--------------------------------------------------------------
void ofApp::mouseMoved(int x, int y) {
}

//--------------------------------------------------------------
void ofApp::mouseDragged(int x, int y, int button) {
	editor.mouseDragged(x, y, button);
}

//--------------------------------------------------------------
void ofApp::mousePressed(int x, int y, int button) {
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
void ofApp::generateMesh() {
	ofLogNotice("cloudModeling") << "generating now...";
	const auto startedAt = ofGetElapsedTimeMillis();
	const int width = canvasSettings.width;
	const int height = canvasSettings.height;
	const float maxHeight = 100.0f;

	// まずはレイヤーを合成した画像を生成
	mergedFbo.begin();
	ofPushStyle();

	ofClear(0, 0, 0, 0);
	editor.paint.drawCanvas(false);

	ofPopStyle();
	mergedFbo.end();



	ofFloatPixels pixels;
	mergedFbo.readToPixels(pixels);
	ofLogNotice("cloudModeling")
		<< "Merged image ready: " << width << " x " << height << ". Building mesh...";

	mesh.clear();
	mesh.setMode(OF_PRIMITIVE_TRIANGLES);

	if (width < 2 || height < 2) {
		ofLogError("cloudModeling") << "Mesh generation failed: invalid canvas size.";
		return;
	}

	// ピクセル番号　→　メッシュ頂点番号
	// 透明なピクセルは-1のまま
	std::vector<int> vertexIds(width * height, -1);

	for (int y = 0; y < height; ++y) {
		for (int x = 0; x < width; ++x) {
			const float alpha = ofClamp(pixels.getColor(x, y).a, 0.0f, 1.0f);

			if (alpha <= 0.0f) {
				continue;
			}

			vertexIds[y * width + x] = static_cast<int>(mesh.getNumVertices());

			// 3D空間の中心にメッシュの中心が来るように、x, yを0.0～1.0から-0.5～0.5に変換する
			// 画像は下向きが+Y、3Dは上向きが+Yなので反転
			const float px = static_cast<float>(x) / (width - 1) * width - width * 0.5f;
			const float py = -static_cast<float>(y) / (height - 1) * height + height * 0.5f;

			mesh.addVertex(glm::vec3(px, py, maxHeight * alpha));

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

	// 表面の頂点を複製して裏面を作る
	// 表の頂点iに対応する裏の頂点は i + frontVertexCount。
	for (int i = 0; i < frontVertexCount; ++i) {
		glm::vec3 position = mesh.getVertex(i);
		position.z = -position.z;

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

	for (const auto& entry : edges) {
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
