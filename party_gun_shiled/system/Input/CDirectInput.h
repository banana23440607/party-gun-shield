#pragma once
//==============================================================================
// CDirectInput.h
//   キーボードとマウスを DirectInput で読む(1つだけのシングルトン)。
//   ふつうは直接使わず、CInputManager(押した瞬間・離した瞬間などをまとめた所)を通して使う
//==============================================================================
#include	<dinput.h>

#pragma comment(lib,"dinput8.lib")
#pragma comment(lib,"dxguid.lib")	

class CDirectInput{
private:
	LPDIRECTINPUT8			m_dinput{};				// DirectInput8オブジェクト
	LPDIRECTINPUTDEVICE8	m_dikeyboard{};			// キーボードデバイス
	LPDIRECTINPUTDEVICE8	m_dimouse{};			// マウスデバイス
	char					m_keybuffer[256]{};		// キーボードバッファ
	char					m_oldkeybuffer[256]{};	// 前回の入力キーボードバッファ
	DIMOUSESTATE2			m_MouseState{};			// マウスの状態
	POINT					m_MousePoint{};			// マウスの位置(窓の中の画素)
	HWND					m_hwnd{};				// 入力を受ける窓
	CDirectInput() :m_dinput(nullptr), m_dikeyboard(nullptr), m_dimouse(nullptr) {  // GetInstance() からだけ作る
	}
public:

	CDirectInput(const CDirectInput&) = delete;
	CDirectInput& operator=(const CDirectInput&) = delete;
	CDirectInput(CDirectInput&&) = delete;
	CDirectInput& operator=(CDirectInput&&) = delete;

	static CDirectInput& GetInstance(){
		static CDirectInput Instance;
		return Instance;
	}

	~CDirectInput(){
		Dispose();
	}

	//----------------------------------
	// DirectInput 初期処理
	//
	//		P1 : インスタンス値
	//		P2 : ウインドウハンドル値
	//		P3 : 窓の幅(画素)
	//		P4 : 窓の高さ(画素)
	//
	//	戻り値
	//		true : 初期化成功
	//		false : 初期化失敗
	//----------------------------------
	bool Init(HINSTANCE hInst,HWND hwnd,int width,int height){
		HRESULT	hr;
		hr = DirectInput8Create(hInst, DIRECTINPUT_VERSION, IID_IDirectInput8, (void **)&m_dinput, NULL);
		if(FAILED(hr)) {
			return false;
		}

		// キーボードデバイス生成
		hr = m_dinput->CreateDevice(GUID_SysKeyboard, &m_dikeyboard, NULL);
		if(FAILED(hr)) {
			return false;
		}

		// データフォーマットの設定
		hr = m_dikeyboard->SetDataFormat(&c_dfDIKeyboard);
		if(FAILED(hr)) {
			return false;
		}
		
		// 協調レベルの設定
		hr = m_dikeyboard->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
		if(FAILED(hr)) {
			return false;
		}

		// マウスデバイス生成
		hr = m_dinput->CreateDevice(GUID_SysMouse, &m_dimouse, NULL);
		if(FAILED(hr)) {
			return false;
		}

		// データフォーマットの設定
		hr = m_dimouse->SetDataFormat(&c_dfDIMouse2);
		if(FAILED(hr)) {
			return false;
		}
		
		// 協調レベルの設定
		hr = m_dimouse->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
		if(FAILED(hr)) {
			return false;
		}

		// デバイスの設定
		DIPROPDWORD diprop;
		diprop.diph.dwSize = sizeof(diprop);
		diprop.diph.dwHeaderSize = sizeof(diprop.diph);
		diprop.diph.dwObj = 0;
		diprop.diph.dwHow = DIPH_DEVICE;
		diprop.dwData = DIPROPAXISMODE_REL;							// 相対値モード
		m_dimouse->SetProperty(DIPROP_AXISMODE, &diprop.diph);		// 軸モードの設定


		DIPROPRANGE diprg;
		diprg.diph.dwSize = sizeof(diprg);
		diprg.diph.dwHeaderSize = sizeof(diprg.diph);
		diprg.diph.dwObj = DIJOFS_X;
		diprg.diph.dwHow = DIPH_BYOFFSET;
		diprg.lMin = 0;
		diprg.lMax = width - 1;

		m_dimouse->SetProperty(DIPROP_RANGE, &diprg.diph);		// Ｘ方向の範囲を指定
		diprg.diph.dwObj = DIJOFS_Y;
		diprg.diph.dwHow = DIPH_BYOFFSET;
		diprg.lMin = 0;
		diprg.lMax = height - 1;
		m_dimouse->SetProperty(DIPROP_RANGE, &diprg.diph);	// Ｙ方向の範囲を指定

		m_hwnd = hwnd;

		return true;
	}

	//----------------------------------
	// マウス状態取得処理
	//----------------------------------
	void GetMouseState(){
		HRESULT	hr;

		GetCursorPos(&m_MousePoint);
		ScreenToClient(m_hwnd, &m_MousePoint);

		// マウスを作れなかった時(Init の失敗)は、動いていない・押していない扱いにする
		if (m_dimouse == nullptr) {
			m_MouseState = {};
			return;
		}

		// デバイスの認識
		hr = m_dimouse->Acquire();

		hr = m_dimouse->GetDeviceState(sizeof(m_MouseState),&m_MouseState);
		if (FAILED(hr)){
			// 読めなかった時(窓が裏にある・マウスが外れた)は、動いていない・押していない扱いにする
			// (前のフレームの値を残すと、視点が回り続けたり、ボタンが押しっぱなしになったりする)
			m_MouseState = {};
			if(hr == DIERR_INPUTLOST){
				// デバイスの認識
				hr = m_dimouse->Acquire();
			}
		}	
	}

	//----------------------------------
	// マウスＸ座標取得処理
	//----------------------------------
	int GetMousePosX() const{return m_MousePoint.x;}

	//----------------------------------
	// マウスＹ座標取得処理
	//----------------------------------
	int GetMousePosY() const{return m_MousePoint.y;}

	// 前のフレームからマウスが動いた量(左右・上下。視点を回すのに使う)
	long GetMouseDeltaX() const { return m_MouseState.lX; }
	long GetMouseDeltaY() const { return m_MouseState.lY; }

	//----------------------------------
	// マウス左ボタンチェック
	//----------------------------------
	bool GetMouseLButtonCheck() const{
		if(m_MouseState.rgbButtons[0] & 0x80){
			return true;
		}else{
			return false;	
		}
	}

	//----------------------------------
	// マウス右ボタンチェック
	//----------------------------------
	bool GetMouseRButtonCheck() const{
		if(m_MouseState.rgbButtons[1] & 0x80){
			return true;
		}else{
			return false;	
		}
	}

	//----------------------------------
	// マウス中央ボタンチェック
	//----------------------------------
	bool GetMouseCButtonCheck() const{
		if(m_MouseState.rgbButtons[2] & 0x80){
			return true;
		}else{
			return false;	
		}
	}




	//----------------------------------
	// キーボードバッファ取得処理
	//----------------------------------
	void GetKeyBuffer(){
		HRESULT	hr;
		// 前回の状態を保存
		memcpy(&m_oldkeybuffer,m_keybuffer,sizeof(m_keybuffer));
		// キーボードを作れなかった時(Init の失敗)は、どのキーも押していない扱いにする
		if (m_dikeyboard == nullptr) {
			memset(m_keybuffer, 0, sizeof(m_keybuffer));
			return;
		}
		// デバイスの認識
		hr = m_dikeyboard->Acquire();
		hr = m_dikeyboard->GetDeviceState(sizeof(m_keybuffer),(LPVOID)&m_keybuffer);
		if (FAILED(hr)) {
			// 読めなかった時(窓が裏にある・キーボードが外れた)は、どのキーも押していない扱いにする(押しっぱなしにならないように)
			memset(m_keybuffer, 0, sizeof(m_keybuffer));
		}
		if(hr == DIERR_INPUTLOST){
			// デバイスの認識
			hr = m_dikeyboard->Acquire();
		}
	}

	//----------------------------------
	// キーが押されているかどうかをチェックする
	//		p1 :　チェックしたいキー番号(DIK_A などの DirectInput のキーの定数)
	//	戻り値
	//		true : 指定されたキーが押されている
	//----------------------------------
	bool CheckKeyBuffer(int keyno){
		if(m_keybuffer[keyno] & 0x80){
			return true;
		}
		else{
			return false;
		}
	}


	//----------------------------------
	// DirectInput 終了処理
	//----------------------------------
	void Dispose(){
		if(m_dikeyboard!=nullptr){
			m_dikeyboard->Release();
		}
		if(m_dimouse!=nullptr){
			m_dimouse->Release();
		}
		if(m_dinput!=nullptr){
			m_dinput->Release();
		}
	}	

};
