#pragma once
#include	"CVertexBuffer.h"
#include	"CIndexBuffer.h"
#include	"CMesh.h"

// メッシュ(CMesh)の頂点・インデックスをGPUのバッファにして描く道具。ワールド行列とマテリアルは呼ぶ側がセットしておく
class CMeshRenderer {
protected:
	CVertexBuffer<VERTEX_3D>	m_VertexBuffer;		// 頂点バッファ
	CIndexBuffer				m_IndexBuffer;		// インデックスバッファ
	int							m_IndexNum = 0;		// インデックス数
public:
	virtual ~CMeshRenderer(){}

	// メッシュから頂点バッファとインデックスバッファを作る
	virtual void Init(CMesh& mesh) 
	{
		m_VertexBuffer.Create(mesh.GetVertices());
		m_IndexBuffer.Create(mesh.GetIndices());
		m_IndexNum = static_cast<int>(mesh.GetIndices().size());
	}

	// 描画前処理(三角形のリストで描く)
	virtual void BeforeDraw()
	{
		ID3D11DeviceContext* devicecontext;

		devicecontext = Renderer::GetDeviceContext();

		// 三角形などの並べ方(トポロジー)をセット
		devicecontext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		m_VertexBuffer.SetGPU();			// 頂点バッファをセット
		m_IndexBuffer.SetGPU();				// インデックスバッファをセット
	}

	// サブセット(メッシュの一部)を描く
	virtual void DrawSubset(unsigned int indexnum,unsigned int baseindex,unsigned int basevertexindex ) 
	{
		Renderer::GetDeviceContext()->DrawIndexed(
			indexnum,								// 描画するインデックス数（面数×３）
			baseindex,								// 最初のインデックスバッファの位置
			basevertexindex);						// 頂点の番号に足す値(サブセットの頂点の開始位置)
	}

	// 全部を三角形のリストで描く
	virtual void Draw() 
	{
		BeforeDraw();								// 描画前処理

		Renderer::GetDeviceContext()->DrawIndexed(
			m_IndexNum,								// 描画するインデックス数（面数×３）
			0,										// 最初のインデックスバッファの位置
			0);										// 頂点バッファの最初から使う
	}

};
