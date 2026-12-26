#pragma once

#include "ofMain.h"
#include "PaintEditor.h"
#include "ofxGui.h"

#include <memory>
#include <vector>

// 入力と描画を取りまとめる。ペイント処理はPaintEditorに委ね、雲の3D生成とプレビューをここで管理する。
class ofApp : public ofBaseApp{

	public:
		// アプリの初期化、フレーム更新、描画。OpenGLのリソースはウィンドウ生成後のsetupで確保する。
		void setup();
		void update();
		void draw();

		// キーボードとポインターのイベント。画面座標のままPaintEditorへ渡す処理と、3D用の入力を分ける。
		void keyPressed(int key);
		void keyReleased(int key);
		void mouseMoved(int x, int y );
		void mouseDragged(int x, int y, int button);
		void mousePressed(int x, int y, int button);
		void mouseReleased(int x, int y, int button);

		void mouseScrolled(int x, int y, float scrollX, float scrollY);
		void exit();

	private:
		// キャンバスの寸法と初期背景色を指定
		paintcoreui::PaintEditor editor {
			paintcore::PaintSettings {
				.width = 450,
				.height = 450,
				.initialBackground = ofColor(50, 50, 50)
			}
		};

		// PenとEraserが使う雲のスタンプ画像。ブラシに渡した後も共有所有する。
		std::shared_ptr<ofImage> cloudStamp;
		// 画像の読み込み成否。失敗時の表示とキャンバスへの入力制御に使う。
		bool cloudStampLoaded = false;

		// キャンバスの設定
		// 縦横比とか参考にするために
		const paintcore::PaintSettings & canvasSettings = editor.paint.getSettings();

		// 軸に沿った正面・背面ビューに切り替えたときの基準距離。
		static constexpr float initialCameraDistance = 600.0f;
		// 3Dビューの回転・移動・ズームと、描画時の視点を管理するカメラ。
		ofEasyCam camera;
		// 3D領域で押し始めたボタンを記録する。-1は該当する押下がない状態。
		int cameraDragButton = -1;
		// メッシュの陰影を出す点光源。ボリュームの減衰計算はシェーダー側で行う。
		ofLight light;
		// 1フレーム分の3D画像を描く先。この画像を下側のビューとキャンバス上の重ね表示で共有する。
		ofFbo fbo3D;
		// キャンバス上に重ねる3D画像の不透明度。
		ofxFloatSlider overlayOpacity;

		// 直方体のガイドラインを描画するFBO
		ofFbo guideFbo;

		// 直方体のガイドラインの不透明度
		ofxFloatSlider guideOpacity;

		// 直方体の各軸方向の長さ
		ofxFloatSlider xLength;
		ofxFloatSlider yLength;
		ofxFloatSlider zLength;

		// 直近のCtrl+Mで生成した頂点・法線・三角形のインデックス。
		ofMesh mesh;

		// CPU状の密度場
		// X方向が最も早く変化する並び
		std::vector<float> volumeDensity;

		// 3Dテクスチャの各軸の分割数。XとYは生成時にキャンバスの寸法から設定する。
		int volumeWidth = 0;
		int volumeHeight = 0;
		int volumeDepth = 0;

		// 以前のZ方向の固定半幅。現在のボリュームのZ方向の全幅にはキャンバス幅を使う。
		float volumeMaxHeight = 100.0f;
		// レイマーチングで進む基本の距離。シェーダーでは最大反復数に収まるよう調整する。
		float volumeStep = 1.0f;

		// 密度1の空間を通過するときの減衰の強さ
		// 大きいほど白く不透明
		float volumeExtinction = 0.01f;

		// テクスチャID
		// 実態はOpenGLが管理
		GLuint volumeTexture = 0;
		// 各画素で3Dテクスチャをたどり、密度から透過率と表示色を計算するシェーダー。
		ofShader volumeShader;

		// GPUへの転送の成否と、現在どちらの3D表示を選んでいるかは別々のフラグで管理する。
		bool volumeReady = false;
		bool showVolume = false;

		void drawViewGizmo();

		// ガイドラインとなる直方体を描画
		void drawGuideBox();

		// Layer4の画像を直方体の3面に転写して保存
		void exportGuideFaces();

		// 見切れた輪郭を点対称に複製して補完し、余白を削除する
		ofPixels restoreFaceContour(
			ofPixels source,
			bool flipX,
			bool flipY) const;

		// 3枚の画像の各軸の寸法を一致させる
		void alignFaceSizes(
			ofPixels & faceX,
			ofPixels & faceY,
			ofPixels & faceZ) const;

		// 直方体の1面を長方形の画像に変換
		ofPixels extractGuideFace(
			const ofFloatPixels & source,
			const glm::vec3 & topLeft,
			const glm::vec3 & horizontal,
			const glm::vec3 & vertical);

		// 小数座標から周囲4ピクセルを使って色を取得
		ofFloatColor sampleLayerColor(
			const ofFloatPixels & source,
			float x,
			float y) const;

		// Vキーのリピートによる連続保存を防ぐ
		bool exportKeyDown = false;

		void snapCameraToAxis(int axis);
		// OSのキーリピート中に、同じ軸の表裏を何度も切り替えないための押下状態。
		bool axisKeyDown[3] = { false, false, false };

		// 画素アルファから閉じた面を生成する。Layer2の有無で頂点の軸と奥行きの求め方を切り替える。
		void generateMesh();

		// レイヤーのシルエットと不透明度からボリュームを生成する。
		void generateVolume();
		void drawVolume();

		// 以前のレイヤー一括読み取り用。現在の生成処理は各レイヤーの画像を直接読み取る。
		ofFbo mergedFbo;
};
