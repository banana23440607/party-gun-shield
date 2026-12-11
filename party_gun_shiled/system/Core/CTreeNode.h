#pragma once
#include <vector>
#include <memory>

// 木の形(親が1つ・子がいくつか)のデータの節1つ。
// モデルの骨(ノード)の名前を、親子の形のまま持つのに使う(CAnimationMesh・AssimpPerse)
template <typename T>
class CTreeNode 
{
public:
	T m_nodedata;                                           // この節のデータ
	CTreeNode<T>* m_parent{};                               // 親(一番上の節は nullptr)
	std::vector<std::unique_ptr<CTreeNode<T>>> m_children;  // 子(この節が持ち主で、この節を消すと一緒に消える)

	// 子を足す(持ち主はこの節に移る。子の m_parent は呼ぶ側が入れる)
	void Addchild(std::unique_ptr<CTreeNode<T>> child) {

		m_children.push_back(std::move(child));
	}
};