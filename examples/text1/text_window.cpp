#include "text_window.h"

using namespace ivf;

TextWindow::TextWindow(TextNodePtr node)
		:UiWindow("TextWindow"),
		m_text(""),
		m_textArray(),
		m_textNode(node),
		m_size(1.0f), 
		m_alignX(int(node->alignX())),
		m_alignY(int(node->alignY()))
{
	m_textArray.fill(0);
	m_text = m_textNode->text();
	std::copy(m_text.begin(), m_text.end(), m_textArray.data());
}

std::shared_ptr<TextWindow> TextWindow::create(ivf::TextNodePtr textNode)
{
	return std::make_shared<TextWindow>(textNode);
}

void TextWindow::doDraw()
{
	if (ImGui::InputText("string", m_textArray.data(), 255))
	{
		m_text = m_textArray.data();
		m_textNode->setText(m_text);
	}

	if (ImGui::SliderFloat("Size", &m_size, 1.0f, 20.0f))
	{
		m_textNode->setSize(m_size);
	}

	if (ImGui::RadioButton("Left", &m_alignX, int(ivf::TextAlignX::Left)))
		m_textNode->setAlignX(ivf::TextAlignX::Left);

	ImGui::SameLine();
	if (ImGui::RadioButton("Center", &m_alignX, int(ivf::TextAlignX::Center)))
		m_textNode->setAlignX(ivf::TextAlignX::Center);

	ImGui::SameLine();	
	if (ImGui::RadioButton("Right", &m_alignX, int(ivf::TextAlignX::Right)))
		m_textNode->setAlignX(ivf::TextAlignX::Right);

	if (ImGui::RadioButton("Bottom", &m_alignY, int(ivf::TextAlignY::Bottom)))
		m_textNode->setAlignY(ivf::TextAlignY::Bottom);

	ImGui::SameLine();
	if (ImGui::RadioButton("Middle", &m_alignY, int(ivf::TextAlignY::Middle)))
		m_textNode->setAlignY(ivf::TextAlignY::Middle);
	
	ImGui::SameLine();
	if (ImGui::RadioButton("Top", &m_alignY, int(ivf::TextAlignY::Top)))
		m_textNode->setAlignY(ivf::TextAlignY::Top);
}
