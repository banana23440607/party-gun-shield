#include "renderer.h"
#include "camera.h"
#include "../../application.h"
#include <chrono>
#include <cmath>

void Camera::Init()
{
}

void Camera::Dispose()
{

}


void Camera::Update()
{

}

void Camera::Draw()
{
	// ビュー行列を作る(左手系)
	m_viewmtx = 
		DirectX::XMMatrixLookAtLH(
			m_position, 
			m_lookat, 
			m_up);

	// DirectXTK(SimpleMath)の行列の関数は右手系。右手系だと三角形の頂点が反時計回りになって描かれなくなるので、XMMatrix〜LHで左手系にする

	Renderer::SetViewMatrix(&m_viewmtx);

	// トゥーン調シェーダーのリムライト・霧・空の計算に使うカメラ位置も、ビュー行列と一緒に送る
	{
		STYLE style = Renderer::GetStyle();
		style.CameraPos = Vector4(m_position.x, m_position.y, m_position.z, 1.0f);
		// 経過時間(空の雲を流すのに使う)。起動からの秒数を、floatの精度が落ちないよう1時間ごとに巻き戻す
		static const auto s_start = std::chrono::steady_clock::now();
		style.Time = static_cast<float>(std::fmod(std::chrono::duration<double>(std::chrono::steady_clock::now() - s_start).count(), 3600.0));
		Renderer::SetStyle(style);
	}

	// 視野角(ラジアン)と、画面の横÷縦
	const float fieldOfView = DirectX::XMConvertToRadians(m_fovDeg);    // 視野角
	
	float aspectRatio = static_cast<float>(Application::GetWidth()) / static_cast<float>(Application::GetHeight());	// アスペクト比	
	// ニアクリップは0.1m。1mだと、壁際や遮蔽物に張り付いた時にカメラから1m以内の面が
	// 描かれず、壁の向こうが透けて見えてしまう。ファーは一番遠い物(地面の端・タイトルの俯瞰)に足りる1000mにして、
	// ニアを小さくした分の遠くの深度の精度(拠点の円と地面のちらつき)を補う
	float nearPlane = 0.1f;
	float farPlane = 1000.0f;
	Renderer::SetCameraDepthInfo(nearPlane, farPlane, fieldOfView);  // 仕上げの輪郭線で、深度を距離に直すのに使う

	//プロジェクション行列の生成
	m_projmtx =
		DirectX::XMMatrixPerspectiveFovLH(
			fieldOfView, 
			aspectRatio, 
			nearPlane, 
			farPlane);

	Renderer::SetProjectionMatrix(&m_projmtx);
}