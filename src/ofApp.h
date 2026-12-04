#pragma once

#include "ofMain.h"
#include "PaintEditor.h"
#include "ofxGui.h"

#include <memory>
#include <vector>

class ofApp : public ofBaseApp{

	public:
		void setup();
		void update();
		void draw();

		void keyPressed(int key);
		void keyReleased(int key);
		void mouseMoved(int x, int y );
		void mouseDragged(int x, int y, int button);
		void mousePressed(int x, int y, int button);
		void mouseReleased(int x, int y, int button);
		void mouseEntered(int x, int y);
		void mouseExited(int x, int y);
		void windowResized(int w, int h);
		void dragEvent(ofDragInfo dragInfo);
		void gotMessage(ofMessage msg);

		void mouseScrolled(int x, int y, float scrollX, float scrollY);
		void exit();

	private:
		paintcoreui::PaintEditor editor {
			[] {
				paintcore::PaintSettings settings;
				settings.width = 600;
				settings.height = 450;
				return settings;
			}()
		};

		std::shared_ptr<ofImage> cloudStamp;
		bool cloudStampLoaded = false;

		// キャンバスの設定
		// 縦横比とか参考にするために
		const paintcore::PaintSettings & canvasSettings = editor.paint.getSettings();

		static constexpr float initialCameraDistance = 600.0f;
		ofEasyCam camera;
		int cameraDragButton = -1;
		ofLight light;
		ofFbo fbo3D;
		ofxFloatSlider overlayOpacity;
		ofMesh mesh;

		// CPU状の密度場
		// X方向が最も早く変化する並び
		std::vector<float> volumeDensity;

		int volumeWidth = 0;
		int volumeHeight = 0;
		int volumeDepth = 600;

		float volumeMaxHeight = 100.0f;
		float volumeStep = 1.0f;

		// 密度1の空間を通過するときの減衰の強さ
		// 大きいほど白く不透明
		float volumeExtinction = 0.01f;

		// テクスチャID
		// 実態はOpenGLが管理
		GLuint volumeTexture = 0;
		ofShader volumeShader;

		bool volumeReady = false;
		bool showVolume = false;

		void drawViewGizmo();
		void snapCameraToAxis(int axis);
		bool axisKeyDown[3] = { false, false, false };

		void generateMesh();

		void generateVolume(bool useOpacity);
		void drawVolume();

		ofFbo mergedFbo;
};
