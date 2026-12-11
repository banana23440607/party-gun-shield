#pragma once

#include	"commontypes.h"
#include	"renderer.h"
#include	"../../application.h"

// 3Dのカメラ。位置・注視点・上の向き・視野角を持ち、Draw()でビュー行列とプロジェクション行列を作ってRendererへ渡す
class Camera {
protected:
	Vector3	m_position = Vector3(0.0f, 50.0f, -100.0f);	// カメラの位置(m)

	Vector3		m_lookat{0,0,0};				// 見ている点(m)
	Vector3		m_up = { 0,1,0 };		// 上の向き			
	Matrix4x4	m_viewmtx{};			// ビュー変換行列
	Matrix4x4   m_projmtx{};			// プロジェクション行列
	float		m_fovDeg = 45.0f;		// 縦方向の視野角(度)。試合のカメラはSetFovDegで広めにする

public:
	virtual ~Camera(){}
	Camera() = default;

	Camera(Vector3 pos, Vector3 lookat,Vector3 up)
		:m_position(pos),m_lookat(lookat),m_up(up) {}

	// Init・Dispose・Updateは中身が無い。行列はDrawで作る
	void Init();
	void Dispose();
	void Update();
	void Draw();	// ビュー行列とプロジェクション行列を作ってRendererへ渡す(描く前に毎フレーム呼ぶ)
	void SetPosition(const Vector3& position) { m_position = position; }
	void SetLookat(const Vector3& position) { m_lookat = position; }
	void SetUP(const Vector3& up) { m_up = up; }
	void SetFovDeg(float fovDeg) { m_fovDeg = fovDeg; }



	Matrix4x4 GetViewMatrix() const { return m_viewmtx; }
	Matrix4x4 GetProjMatrix() const { return m_projmtx; }

	Vector3 GetPosition() const{
		return m_position;
	}
	Vector3 GetLookat() const{
		return m_lookat;
	}
};
