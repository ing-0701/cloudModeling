#include "ofMain.h"
#include "ofApp.h"

//========================================================================
// アプリの入口。ウィンドウとOpenGLコンテキストを作ってからofAppをイベントループに接続する。
int main( ){

	//Use ofGLFWWindowSettings for more options like multi-monitor fullscreen
	ofGLWindowSettings settings;
	// 左に600×450のキャンバスと同じ大きさの3Dビューを縦に並べ、右に操作欄を置く初期の大きさ。
	settings.setSize(900, 900);
	settings.windowMode = OF_WINDOW; //can also be OF_FULLSCREEN

	auto window = ofCreateWindow(settings);

	ofRunApp(window, std::make_shared<ofApp>());
	// このループがsetup、毎フレームのupdateとdraw、入力イベントの配送を担当する。
	ofRunMainLoop();

}
