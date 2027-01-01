#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Projects/ProjectManager.hpp"
#include "Projects/RecentProjects.hpp"
#include "Projects/ProjectBuild.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/RenderGraph.hpp"
#include "Rendering/Shader.hpp"
#include "Platform/Input.hpp"
#include "Platform/Platform.hpp"
#include "Core/Logger.hpp"
#include "Core/File.hpp"
#include "Core/Time.hpp"
#include "Core/Settings.hpp"
#include "Core/Events.hpp"

#include "../Assets/shaders/includes/ShaderTypes.h"
#include <chrono>
#include <cstdio>

static Entity hubColumn;
static Entity hubHeader;
static Entity hubListBackdrop;
static Entity newProjectModalRoot;
static Entity newProjectCard;

static Entity exportDirInput;
static F32 savedPostProcessScrollY = 0.0f;
static Entity postProcessScrollViewport{};
static F32 savedInputMapScrollY = 0.0f;
static Entity inputMapScrollViewport{};
static F32 savedSceneBrowserScrollY = 0.0f;
static Entity sceneBrowserScrollViewport{};
static ScrollAreaEntities hubRecentScroll{};
static Entity newProjectNameInput;
static Entity newProjectDirInput;
static Entity hubErrorText;

static String FormatRelativeTime(U64 unixSeconds)
{
	using namespace std::chrono;

	U64 now = static_cast<U64>(duration_cast<seconds>(system_clock::now().time_since_epoch()).count());
	if (unixSeconds == 0 || unixSeconds > now) { return "Just now"; }
	U64 diff = now - unixSeconds;
	if (diff < 60) { return "Just now"; }
	if (diff < 3600) { return String(FORMAT, diff / 60, "m ago"); }
	if (diff < 86400) { return String(FORMAT, diff / 3600, "h ago"); }
	return String(FORMAT, diff / 86400, "d ago");
}

void Editor::BuildSaveMenu()
{
	EditorUI::ModalFrame mf = EditorUI::BeginModal(EditorModalManager::Backdrop(), "Save Scene As", 320.0f, 400.0f, 266.0f, 266.0f, 20.0f, 20.0f);
	Entity saveMenuCard = mf.card;
	const F32 pad = mf.pad;
	const F32 innerW = mf.innerW;

	UI::CreateLabel({ { pad, 52.0f }, { innerW, 18_px } }, "Scene Name", 14.0f, EditorTheme::TextMuted, saveMenuCard, false, false, true);

	static String saveAsSceneType;
	saveAsSceneType = currentSceneType.Empty() ? String("Default") : currentSceneType;

	Entity setStartCheckbox = UI::CreateCheckbox({ { pad, 158_px }, { 18_px, 18_px } }, "Set as Project Start Scene", false, saveMenuCard, true);

	Entity errLabel = UI::CreateText(
		{ { pad, 184_px }, { innerW, 18_px } },
		"", 13_px, false, true, { 0.95f, 0.38f, 0.38f, 1.0f }, saveMenuCard
	);
	errLabel.AddComponent<UIIgnoreHitTest>();

	auto ConfirmSaveLevel = [setStartCheckbox, errLabel](const String& name) {
		if (!EditorUI::IsValidFileName(name))
		{
			if (Registry::IsAlive(errLabel.Id()))
			{
				Registry::GetComponent<UIText>(errLabel.Id()).text = "Enter a valid file name.";
			}
			return;
		}

		currentSceneType = saveAsSceneType;
		Editor::SaveLevel(name);
		bool updateStart = Registry::IsAlive(setStartCheckbox.Id()) &&
			Registry::HasComponent<UICheckbox>(setStartCheckbox.Id()) &&
			Registry::GetComponent<UICheckbox>(setStartCheckbox.Id()).checked;
		if (updateStart)
		{
			SceneManager::SetStartScene(String(FORMAT, "scenes/", name, ".scene"));
			SetStatusToast("Saved scene '" + name + "' and set as Start Scene.");
		}
		else
		{
			SetStatusToast("Saved scene '" + name + "'.");
		}
		UI::ClearFocus();
		EditorModalManager::Close();
		UpdateStatusText();
	};

	Entity levelNameInput = UI::CreateTextInput({ { pad, 74_px }, { innerW, 34_px } }, {}, ConfirmSaveLevel, saveMenuCard, true);
	UI::SetTextInputText(levelNameInput, currentLevel, "Scene name...");

	Entity typeLbl = UI::CreateText(
		{ { pad, 118_px }, { 92_px, 28_px } },
		"Scene Type", 13_px, false, false, EditorTheme::TextMuted, saveMenuCard
	);
	typeLbl.GetComponent<UIText>().verticalCenter = true;
	typeLbl.AddComponent<UIIgnoreHitTest>();

	auto typeBtnId = std::make_shared<Entity>();
	Button typeCycleBtn = UI::CreateButton(
		{ { pad + 96.0f, 118_px }, { innerW - 96.0f, 28_px } },
		saveAsSceneType,
		[typeBtnId]() {
			Vector<String> types = SceneManager::GetRegisteredSceneTypes();
			if (types.Empty()) { return; }
			U64 idx = types.Find(saveAsSceneType);
			U64 next = (idx == U64_MAX) ? 0 : ((idx + 1) % types.Size());
			saveAsSceneType = types[next];
			if (typeBtnId->Valid() && Registry::IsAlive(typeBtnId->Id()) && Registry::HasComponent<UIHierarchy>(typeBtnId->Id()))
			{
				const Vector<Entity>& children = Registry::GetComponent<UIHierarchy>(typeBtnId->Id()).children;
				for (Entity ch : children)
				{
					if (ch.Valid() && Registry::IsAlive(ch.Id()) && Registry::HasComponent<UIText>(ch.Id()))
					{
						Registry::GetComponent<UIText>(ch.Id()).text = saveAsSceneType;
						break;
					}
				}
			}
		},
		EditorTheme::ButtonIdle, saveMenuCard, true, true
	);
	*typeBtnId = typeCycleBtn.entity;

	F32 btnGap = 12.0f;
	F32 btnW = (innerW - btnGap) * 0.5f;

	UI::CreateButton(
		{ { pad, 212_px }, { btnW, 36_px } },
		"Save",
		[levelNameInput, ConfirmSaveLevel]() {
			if (!Registry::IsAlive(levelNameInput.Id())) { return; }
			ConfirmSaveLevel(Registry::GetComponent<UITextInput>(levelNameInput.Id()).text);
		},
		EditorTheme::PlayActive, saveMenuCard, true, true
	);

	UI::CreateButton(
		{ { pad + btnW + btnGap, 212_px }, { btnW, 36_px } },
		"Cancel",
		[]() {
		UI::ClearFocus();
		EditorModalManager::Close();
	},
		EditorTheme::ButtonIdle,
		saveMenuCard,
		true,
		true
	);

}

void Editor::BuildProjectSettingsMenu()
{
	if (!ProjectManager::HasActiveProject()) { EditorModalManager::Close(); return; }

	const ProjectConfig& cfg = ProjectManager::Active().config;

	EditorUI::ModalFrame mf = EditorUI::BeginModal(EditorModalManager::Backdrop(), "Project Settings", 380.0f, 520.0f, 560.0f, 560.0f, 20.0f, 20.0f);
	Entity projectSettingsCard = mf.card;
	const F32 cardH = mf.cardH;
	const F32 pad = mf.pad;
	const F32 innerW = mf.innerW;

	TabBarEntities settingsTabs = UI::CreateTabBar(
		{ { pad, 46_px }, { innerW, cardH - 108.0f } },
		projectSettingsCard, 28.0f, true
	);
	Entity generalTab = UI::AddTab(settingsTabs.root, "General", true);
	Entity discordTab = UI::AddTab(settingsTabs.root, "Discord", true);

	// ---- General Tab ----
	ScrollAreaEntities genScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, generalTab, true);
	const F32 gW = innerW - 18.0f;
	F32 gy = 8.0f;

	Entity nameLbl = UI::CreateText({ { 0_px, gy }, { gW, 18_px } }, "Project Name", 13_px, false, false, EditorTheme::TextMuted, genScroll.content);
	nameLbl.AddComponent<UIIgnoreHitTest>();
	gy += 18.0f;
	Entity nameInput = UI::CreateTextInput({ { 0_px, gy }, { gW, 30_px } }, genScroll.content, true);
	UI::SetTextInputText(nameInput, cfg.name, "Project name");
	gy += 38.0f;

	Entity sceneLbl = UI::CreateText({ { 0_px, gy }, { gW, 18_px } }, "Start Scene (relative to assets/)", 13_px, false, false, EditorTheme::TextMuted, genScroll.content);
	sceneLbl.AddComponent<UIIgnoreHitTest>();
	gy += 18.0f;
	Entity sceneInput = UI::CreateTextInput({ { 0_px, gy }, { gW, 30_px } }, genScroll.content, true);
	UI::SetTextInputText(sceneInput, cfg.startScene, "scenes/main.scene");
	gy += 38.0f;

	Entity iconLbl = UI::CreateText({ { 0_px, gy }, { gW, 18_px } }, "Custom Game Icon .ico (relative to assets/, optional)", 13_px, false, false, EditorTheme::TextMuted, genScroll.content);
	iconLbl.AddComponent<UIIgnoreHitTest>();
	gy += 18.0f;
	Entity iconInput = UI::CreateTextInput({ { 0_px, gy }, { gW, 30_px } }, genScroll.content, true);
	UI::SetTextInputText(iconInput, cfg.iconPath, "icons/game.ico");
	gy += 38.0f;

	F32 halfW = (gW - 12.0f) * 0.5f;
	Entity widthLbl = UI::CreateText({ { 0_px, gy }, { halfW, 18_px } }, "Target Width", 13_px, false, false, EditorTheme::TextMuted, genScroll.content);
	widthLbl.AddComponent<UIIgnoreHitTest>();
	Entity heightLbl = UI::CreateText({ { halfW + 12.0f, gy }, { halfW, 18_px } }, "Target Height", 13_px, false, false, EditorTheme::TextMuted, genScroll.content);
	heightLbl.AddComponent<UIIgnoreHitTest>();
	gy += 18.0f;

	Entity widthInput = UI::CreateTextInput({ { 0_px, gy }, { halfW, 30_px } }, genScroll.content, true);
	Registry::GetComponent<UITextInput>(widthInput.Id()).type = UITextInput::InputType::Integer;
	UI::SetTextInputText(widthInput, String(FORMAT, cfg.targetWidth), "1920");

	Entity heightInput = UI::CreateTextInput({ { halfW + 12.0f, gy }, { halfW, 30_px } }, genScroll.content, true);
	Registry::GetComponent<UITextInput>(heightInput.Id()).type = UITextInput::InputType::Integer;
	UI::SetTextInputText(heightInput, String(FORMAT, cfg.targetHeight), "1080");
	gy += 38.0f;

	Entity unitLbl = UI::CreateText({ { 0_px, gy + 4.0f }, { gW * 0.60f, 18_px } }, "Unit Size (Pixels Per Unit)", 13_px, false, false, EditorTheme::TextMuted, genScroll.content);
	unitLbl.AddComponent<UIIgnoreHitTest>();
	Entity unitInput = UI::CreateTextInput({ { gW * 0.62f, gy }, { gW * 0.38f, 26_px } }, genScroll.content, true);
	Registry::GetComponent<UITextInput>(unitInput.Id()).type = UITextInput::InputType::Integer;
	UI::SetTextInputText(unitInput, String(FORMAT, cfg.unitSize), "16");
	gy += 32.0f;

	constexpr U32 kUnitPresets[] = { 8, 16, 24, 32, 64 };
	const F32 uGap = 5.0f;
	const F32 uBtnW = (gW - uGap * 4.0f) / 5.0f;
	for (U32 ui = 0; ui < CountOf32(kUnitPresets); ++ui)
	{
		U32 upx = kUnitPresets[ui];
		UI::CreateButton(
			{ { (uBtnW + uGap) * (F32)ui, gy }, { uBtnW, 24_px } },
			String(FORMAT, upx, " px"),
			[upx, unitInput]() {
			if (Registry::IsAlive(unitInput.Id()))
			{
				UI::SetTextInputText(unitInput, String(FORMAT, upx), "16");
			}
		},
			EditorTheme::ButtonIdle,
			genScroll.content,
			true,
			true
		);
	}
	gy += 32.0f;

	const U32 curFps = Settings::TargetFramerate();
	Entity fpsLbl = UI::CreateText({ { 0_px, gy }, { gW * 0.60f, 18_px } }, "Render Framerate Cap (60 - 240 FPS)", 13_px, false, false, EditorTheme::TextMuted, genScroll.content);
	fpsLbl.AddComponent<UIIgnoreHitTest>();

	Entity fpsValTxt = UI::CreateText({ { gW * 0.60f, gy }, { gW * 0.40f, 18_px } }, String(FORMAT, curFps, " FPS"), 13_px, false, true, EditorTheme::TextPrimary, genScroll.content);
	fpsValTxt.GetComponent<UIText>().alignment = TextAlignment::Right;
	fpsValTxt.AddComponent<UIIgnoreHitTest>();
	gy += 20.0f;

	Entity fpsSlider = UI::CreateSlider(
		{ { 0_px, gy }, { gW, 14_px } },
		(F32)Settings::MinFramerateCap,
		(F32)Settings::MaxFramerateCap,
		(F32)curFps,
		[fpsValTxt](F32 val) {
			Settings::SetTargetFramerate((U32)Math::Round(val));
			if (Registry::IsAlive(fpsValTxt.Id()))
			{
				Registry::GetComponent<UIText>(fpsValTxt.Id()).text.FormatAssign("{} FPS", Settings::TargetFramerate());
			}
		},
		genScroll.content,
		true
	);
	gy += 20.0f;

	constexpr U32 kFpsPresets[] = { 60, 120, 144, 240 };
	const F32 pGap = 6.0f;
	const F32 pBtnW = (gW - pGap * 3.0f) * 0.25f;
	for (U32 pi = 0; pi < CountOf32(kFpsPresets); ++pi)
	{
		U32 pf = kFpsPresets[pi];
		UI::CreateButton(
			{ { (pBtnW + pGap) * (F32)pi, gy }, { pBtnW, 24_px } },
			String(FORMAT, pf, " FPS"),
			[pf, fpsSlider, fpsValTxt]() {
			Settings::SetTargetFramerate(pf);
			if (Registry::IsAlive(fpsSlider.Id()))
			{
				Registry::GetComponent<UISlider>(fpsSlider.Id()).value = (F32)pf;
			}
			if (Registry::IsAlive(fpsValTxt.Id()))
			{
				Registry::GetComponent<UIText>(fpsValTxt.Id()).text.FormatAssign("{} FPS", pf);
			}
		},
			EditorTheme::ButtonIdle,
			genScroll.content,
			true,
			true
		);
	}
	gy += 32.0f;

	UI::CreateButton(
		{ { 0_px, gy }, { gW, 28_px } },
		currentLevel.Empty() ? "Link Current Scene to Start Scene (Save first)" : ("Link Scene '" + currentLevel + "' to Start Scene"),
		[sceneInput]() {
		if (currentLevel.Empty())
		{
			SetStatusToast("Save or load a scene first before linking to Start Scene.", true);
			return;
		}
		String scenePath = String(FORMAT, "scenes/", currentLevel, ".scene");
		if (Registry::IsAlive(sceneInput.Id()))
		{
			UI::SetTextInputText(sceneInput, scenePath, "scenes/main.scene");
		}
		SceneManager::SetStartScene(scenePath);
		SetStatusToast("Start Scene linked to '" + scenePath + "'.");
	},
		EditorTheme::ButtonIdle,
		genScroll.content,
		true,
		true
	);
	gy += 38.0f;
	UI::CreateContainer({ { 0_px, gy }, { gW, 4_px } }, genScroll.content).AddComponent<UIIgnoreHitTest>();

	// ---- Discord Tab (Standalone / Exported Game Rich Presence) ----
	ScrollAreaEntities discScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, discordTab, true);
	F32 dy = 8.0f;

	Entity discNote = UI::CreateText(
		{ { 0_px, dy }, { gW, 34_px } },
		"Configure your game's Discord Rich Presence for Runtime and Exported builds. (The Editor automatically displays Nihility Engine + active project.)",
		12_px, true, false, EditorTheme::TextMuted, discScroll.content
	);
	discNote.AddComponent<UIIgnoreHitTest>();
	dy += 40.0f;

	Entity discEnabledCb = UI::CreateCheckbox(
		{ { 0_px, dy }, { 18_px, 18_px } },
		"Enable Discord Rich Presence in Built Game",
		cfg.discordEnabled, discScroll.content, true
	);
	dy += 28.0f;

	auto AddDiscInput = [&](StringView label, const String& initialVal, StringView hint) -> Entity
	{
		Entity l = UI::CreateText({ { 0_px, dy }, { gW, 16_px } }, String(label), 12_px, false, false, EditorTheme::TextMuted, discScroll.content);
		l.AddComponent<UIIgnoreHitTest>();
		dy += 17.0f;
		Entity inp = UI::CreateTextInput({ { 0_px, dy }, { gW, 28_px } }, discScroll.content, true);
		UI::SetTextInputText(inp, initialVal, String(hint));
		dy += 34.0f;
		return inp;
	};

	Entity discAppIdInput = AddDiscInput("Discord Application ID", cfg.discordAppId, "e.g. 1234567890123456789");
	Entity discPubKeyInput = AddDiscInput("Discord Public Key (optional)", cfg.discordPublicKey, "Hex public key from Discord Developer Portal");
	Entity discDetailsInput = AddDiscInput("Default Details (Line 1)", cfg.discordDetails, "e.g. Exploring the Cavern");
	Entity discStateInput = AddDiscInput("Default State (Line 2)", cfg.discordState, "e.g. In Game");

	// Large / Small image keys side-by-side
	Entity lgKeyLbl = UI::CreateText({ { 0_px, dy }, { halfW, 16_px } }, "Large Image Asset Key", 12_px, false, false, EditorTheme::TextMuted, discScroll.content);
	lgKeyLbl.AddComponent<UIIgnoreHitTest>();
	Entity lgTxtLbl = UI::CreateText({ { halfW + 12.0f, dy }, { halfW, 16_px } }, "Large Image Tooltip", 12_px, false, false, EditorTheme::TextMuted, discScroll.content);
	lgTxtLbl.AddComponent<UIIgnoreHitTest>();
	dy += 17.0f;
	Entity discLgKeyInput = UI::CreateTextInput({ { 0_px, dy }, { halfW, 28_px } }, discScroll.content, true);
	UI::SetTextInputText(discLgKeyInput, cfg.discordLargeImageKey, "game_logo");
	Entity discLgTxtInput = UI::CreateTextInput({ { halfW + 12.0f, dy }, { halfW, 28_px } }, discScroll.content, true);
	UI::SetTextInputText(discLgTxtInput, cfg.discordLargeImageText, cfg.name);
	dy += 34.0f;

	Entity smKeyLbl = UI::CreateText({ { 0_px, dy }, { halfW, 16_px } }, "Small Image Asset Key", 12_px, false, false, EditorTheme::TextMuted, discScroll.content);
	smKeyLbl.AddComponent<UIIgnoreHitTest>();
	Entity smTxtLbl = UI::CreateText({ { halfW + 12.0f, dy }, { halfW, 16_px } }, "Small Image Tooltip", 12_px, false, false, EditorTheme::TextMuted, discScroll.content);
	smTxtLbl.AddComponent<UIIgnoreHitTest>();
	dy += 17.0f;
	Entity discSmKeyInput = UI::CreateTextInput({ { 0_px, dy }, { halfW, 28_px } }, discScroll.content, true);
	UI::SetTextInputText(discSmKeyInput, cfg.discordSmallImageKey, "optional_badge");
	Entity discSmTxtInput = UI::CreateTextInput({ { halfW + 12.0f, dy }, { halfW, 28_px } }, discScroll.content, true);
	UI::SetTextInputText(discSmTxtInput, cfg.discordSmallImageText, "");
	dy += 36.0f;
	UI::CreateContainer({ { 0_px, dy }, { gW, 4_px } }, discScroll.content).AddComponent<UIIgnoreHitTest>();

	// ---- Footer Buttons ----
	F32 btnGap = 12.0f;
	F32 btnW = (innerW - btnGap) * 0.5f;
	F32 footY = cardH - 48.0f;

	UI::CreateButton(
		{ { pad, footY }, { btnW, 34_px } },
		"Save Settings",
		[nameInput, sceneInput, iconInput, widthInput, heightInput, unitInput,
		discEnabledCb, discAppIdInput, discPubKeyInput, discDetailsInput, discStateInput,
		discLgKeyInput, discLgTxtInput, discSmKeyInput, discSmTxtInput]() {
		if (!ProjectManager::HasActiveProject()) { return; }

		Project& proj = ProjectManager::ActiveMutable();
		if (Registry::IsAlive(nameInput.Id()))
		{
			String newName = Registry::GetComponent<UITextInput>(nameInput.Id()).text;
			if (EditorUI::IsValidFileName(newName)) { proj.config.name = newName; }
		}
		if (Registry::IsAlive(sceneInput.Id()))
		{
			proj.config.startScene = Registry::GetComponent<UITextInput>(sceneInput.Id()).text;
		}
		if (Registry::IsAlive(iconInput.Id()))
		{
			proj.config.iconPath = Registry::GetComponent<UITextInput>(iconInput.Id()).text;
		}
		if (Registry::IsAlive(widthInput.Id()))
		{
			const String& wStr = Registry::GetComponent<UITextInput>(widthInput.Id()).text;
			if (!wStr.Empty())
			{
				I32 parsed = std::atoi(wStr.CStr());
				if (parsed >= 320 && parsed <= 7680) { proj.config.targetWidth = (U32)parsed; }
			}
		}
		if (Registry::IsAlive(heightInput.Id()))
		{
			const String& hStr = Registry::GetComponent<UITextInput>(heightInput.Id()).text;
			if (!hStr.Empty())
			{
				I32 parsed = std::atoi(hStr.CStr());
				if (parsed >= 240 && parsed <= 4320) { proj.config.targetHeight = (U32)parsed; }
			}
		}
		if (Registry::IsAlive(unitInput.Id()))
		{
			const String& uStr = Registry::GetComponent<UITextInput>(unitInput.Id()).text;
			if (!uStr.Empty())
			{
				I32 parsed = std::atoi(uStr.CStr());
				if (parsed >= 4 && parsed <= 256)
				{
					proj.config.unitSize = static_cast<U32>(parsed);
					Tilemap::SetUnitSize(static_cast<F32>(proj.config.unitSize));
				}
			}
		}

		if (Registry::IsAlive(discEnabledCb.Id()) && Registry::HasComponent<UICheckbox>(discEnabledCb.Id()))
		{
			proj.config.discordEnabled = Registry::GetComponent<UICheckbox>(discEnabledCb.Id()).checked;
		}
		auto ReadInput = [](Entity e, String& dst) {
			if (Registry::IsAlive(e.Id())) { dst = Registry::GetComponent<UITextInput>(e.Id()).text; }
		};
		ReadInput(discAppIdInput, proj.config.discordAppId);
		ReadInput(discPubKeyInput, proj.config.discordPublicKey);
		ReadInput(discDetailsInput, proj.config.discordDetails);
		ReadInput(discStateInput, proj.config.discordState);
		ReadInput(discLgKeyInput, proj.config.discordLargeImageKey);
		ReadInput(discLgTxtInput, proj.config.discordLargeImageText);
		ReadInput(discSmKeyInput, proj.config.discordSmallImageKey);
		ReadInput(discSmTxtInput, proj.config.discordSmallImageText);

		Settings::Save();

		if (ProjectManager::SaveActive())
		{
			Platform::SetWindowTitle(L"Nihility Editor - " + ConvertString<CW>(proj.config.name));
			SyncDiscordPresence();
			SetStatusToast("Saved project settings.");
		}
		else
		{
			SetStatusToast("Failed to save .proj file.", true);
		}

		UI::ClearFocus();
		EditorModalManager::Close();
		UpdateStatusText();
	},
		EditorTheme::PlayActive,
		projectSettingsCard,
		true,
		true
	);

	UI::CreateButton(
		{ { pad + btnW + btnGap, footY }, { btnW, 34_px } },
		"Cancel",
		[]() {
		UI::ClearFocus();
		EditorModalManager::Close();
	},
		EditorTheme::ButtonIdle,
		projectSettingsCard,
		true,
		true
	);

}

void Editor::BuildExportMenu()
{
	if (!ProjectManager::HasActiveProject()) { EditorModalManager::Close(); return; }

	const Project& proj = ProjectManager::Active();

	EditorUI::ModalFrame mf = EditorUI::BeginModal(EditorModalManager::Backdrop(), "Export Standalone Game (Release)", 360.0f, 520.0f, 264.0f, 264.0f, 20.0f, 20.0f);
	Entity exportMenuCard = mf.card;
	const F32 pad = mf.pad;
	const F32 innerW = mf.innerW;

	Entity desc = UI::CreateText(
		{ { pad, 46_px }, { innerW, 36_px } },
		"Builds Release game DLL, precompiles SPIR-V shaders (no Slang DLLs), and bundles renamed Runtime executable + assets.",
		13_px, true, false, EditorTheme::TextMuted, exportMenuCard
	);
	desc.AddComponent<UIIgnoreHitTest>();

	Entity dirLbl = UI::CreateText({ { pad, 92_px }, { innerW, 18_px } }, "Output Folder", 13_px, false, false, EditorTheme::TextMuted, exportMenuCard);
	dirLbl.AddComponent<UIIgnoreHitTest>();

	F32 browseW = 86.0f;
	exportDirInput = UI::CreateTextInput({ { pad, 112_px }, { innerW - browseW - 8.0f, 34_px } }, exportMenuCard, true);
	Path defaultOut = pendingExportDir.Empty() ? (proj.rootDirectory / "builds") : pendingExportDir;
	UI::SetTextInputText(exportDirInput, defaultOut.Str(), "Select output folder...");

	UI::CreateButton(
		{ { pad + innerW - browseW, 112_px }, { browseW, 34_px } },
		"Browse",
		[]() {
		Path folder = Platform::PickFolderDialog();
		if (!folder.Empty() && Registry::IsAlive(exportDirInput.Id()))
		{
			UI::SetTextInputText(exportDirInput, folder.Str());
		}
	},
		EditorTheme::ButtonIdle,
		exportMenuCard,
		true,
		true
	);

	Entity exportStatusClip = UI::CreateContainer({ { pad, 154_px }, { innerW, 46_px } }, exportMenuCard);
	exportStatusClip.AddComponent<UIClipMask>();
	exportStatusClip.AddComponent<UIIgnoreHitTest>();

	exportStatusText = UI::CreateText(
		{ { 0_px, 0_px }, { innerW, 46_px } },
		"", 13_px, true, false, EditorTheme::TextPrimary, exportStatusClip
	);
	exportStatusText.AddComponent<UIIgnoreHitTest>();

	F32 btnGap = 10.0f;
	F32 btnW = (innerW - btnGap * 2.0f) / 3.0f;

	UI::CreateButton(
		{ { pad, 210_px }, { btnW, 36_px } },
		"Export Build",
		[]() {
		if (!Registry::IsAlive(exportDirInput.Id())) { return; }
		const String& dirStr = Registry::GetComponent<UITextInput>(exportDirInput.Id()).text;
		if (dirStr.Empty())
		{
			if (Registry::IsAlive(exportStatusText.Id()))
			{
				UIText& t = Registry::GetComponent<UIText>(exportStatusText.Id());
				t.color = { 0.95f, 0.38f, 0.38f, 1.0f };
				t.text = "Please choose an output folder.";
			}
			return;
		}
		pendingExportDir = Path(dirStr.View());
		if (Registry::IsAlive(exportStatusText.Id()))
		{
			UIText& t = Registry::GetComponent<UIText>(exportStatusText.Id());
			t.color = EditorTheme::TextMuted;
			t.text = "Building Release module and precompiling shaders...";
		}
		pendingPlayAction = PendingPlayAction::ExportGame;
	},
		EditorTheme::PlayActive,
		exportMenuCard,
		true,
		true
	);

	UI::CreateButton(
		{ { pad + btnW + btnGap, 210_px }, { btnW, 36_px } },
		"Open Folder",
		[]() {
		Path target = lastExportedPackageDir;
		if (target.Empty() && Registry::IsAlive(exportDirInput.Id()))
		{
			target = Path(Registry::GetComponent<UITextInput>(exportDirInput.Id()).text.View());
		}
		if (!target.Empty() && FileSystem::IsDirectory(target))
		{
			Platform::OpenPathInExplorer(target);
		}
		else
		{
			SetStatusToast("Export folder does not exist yet.", true);
		}
	},
		EditorTheme::ButtonIdle,
		exportMenuCard,
		true,
		true
	);

	UI::CreateButton(
		{ { pad + (btnW + btnGap) * 2.0f, 210_px }, { btnW, 36_px } },
		"Close",
		[]() {
		UI::ClearFocus();
		EditorModalManager::Close();
	},
		EditorTheme::ButtonIdle,
		exportMenuCard,
		true,
		true
	);

}

void Editor::BuildLoadMenu()
{
	EditorUI::ModalFrame mf = EditorUI::BeginModal(EditorModalManager::Backdrop(), "Load Level", 300.0f, 380.0f, 220.0f, 400.0f, 20.0f, 20.0f, 48.0f);
	Entity loadMenuCard = mf.card;
	const F32 cardH = mf.cardH;
	const F32 pad = mf.pad;
	const F32 innerW = mf.innerW;

	F32 listTop = 52.0f;
	F32 listH = Math::Max(80.0f, cardH - listTop - 60.0f);
	Entity listBox = UI::CreatePanel({ { pad, listTop }, { innerW, listH } }, EditorTheme::Surface, loadMenuCard);
	UI::SetBorder(listBox, 1.0f, EditorTheme::BorderSubtle, 4.0f);
	ScrollAreaEntities scroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, listBox, true);

	Hashset<String> seenNames;
	Vector<String> levels;

	auto CollectStems = [&](StringView virtualDir, StringView ext)
	{
		Path dir = FileIO::ResolvePath(virtualDir);
		if (dir.Empty() || !FileSystem::IsDirectory(dir)) { return; }

		for (const DirectoryEntry& entry : FileSystem::ListDirectory(dir))
		{
			if (!entry.isRegularFile) { continue; }
			if (entry.path.ExtensionView() == ext)
			{
				String stem(entry.path.StemView());
				if (seenNames.Insert(stem))
				{
					levels.Push(Move(stem));
				}
			}
		}
	};

	CollectStems("assets://tilemaps", ".tilemap");
	CollectStems("assets://scenes", ".entities");
	std::sort(levels.begin(), levels.end());

	if (levels.Empty())
	{
		Entity empty = UI::CreateText(
			{ { 12_px, 12_px }, { innerW - 24.0f, 24_px } },
			"No saved levels in this project yet.", 14_px, false, true, EditorTheme::TextMuted, scroll.content
		);
		empty.AddComponent<UIIgnoreHitTest>();
	}
	else
	{
		F32 curY = 4.0f;
		F32 rowW = Math::Max(80.0f, innerW - 24.0f);
		for (U32 i = 0; i < (U32)levels.Size(); ++i)
		{
			const String levelName = levels[i];
			UI::CreateButton(
				{ { 8_px, curY }, { rowW, 34_px } },
				levelName,
				[levelName]() {
				Editor::LoadLevel(levelName);
				EditorModalManager::Close();
				UpdateStatusText();
			},
				EditorTheme::ButtonIdle,
				scroll.content,
				true,
				true
			);
			curY += 40.0f;

		}
	}

	UI::CreateButton(
		{ { pad, cardH - 48.0f }, { innerW, 34_px } },
		"Cancel",
		[]() {
		EditorModalManager::Close();
	},
		EditorTheme::ButtonIdle,
		loadMenuCard,
		true,
		true
	);

}


void Editor::BuildProjectHub()
{
	projectHubRoot = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, EditorTheme::BgDark);

	hubColumn = UI::CreateContainer({ { 40_px, 36_px }, { 820_px, 600_px } }, projectHubRoot);
	hubHeader = UI::CreateContainer({ { 0_px, 0_px }, { 100_pw, 48_px } }, hubColumn);

	Entity title = UI::CreateText({ { 0_px, 0_px }, { 360_px, 48_px } }, "Nihility Project Hub", 26_px, false, true, EditorTheme::TextPrimary, hubHeader);
	title.GetComponent<UIText>().verticalCenter = true;
	title.AddComponent<UIIgnoreHitTest>();

	UI::CreateButton(
		{ { -276_px, 6_px }, { 132_px, 36_px }, { 1.0f, 0.0f } },
		"New Project",
		[]() {
		UI::SetTextInputText(newProjectNameInput, "NewProject", "Project name");
		UI::SetTextInputText(newProjectDirInput, "", "Select parent folder...");
		Registry::GetComponent<UIText>(hubErrorText.Id()).text.Clear();
		UI::SetHidden(newProjectModalRoot, false);
		UI::BringWindowToFront(newProjectModalRoot.Id());
	},
		EditorTheme::ButtonActive,
		hubHeader,
		true,
		true
	);

	UI::CreateButton(
		{ { -136_px, 6_px }, { 136_px, 36_px }, { 1.0f, 0.0f } },
		"Open Existing",
		[]() {
		Path picked = Platform::OpenProjectFileDialog();
		if (!picked.Empty())
		{
			ProjectManager::RequestOpen(picked);
		}
	},
		EditorTheme::ButtonIdle,
		hubHeader,
		true,
		true
	);

	Entity sep = UI::CreatePanel({ { 0_px, 54_px }, { 100_pw, 1_px } }, EditorTheme::BorderSubtle, hubColumn);
	sep.AddComponent<UIIgnoreHitTest>();

	hubListBackdrop = UI::CreatePanel({ { 0_px, 64_px }, { 100_pw, 500_px } }, EditorTheme::Surface, hubColumn);
	UI::SetBorder(hubListBackdrop, 1.0f, EditorTheme::BorderSubtle, 6.0f);
	hubRecentScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, hubListBackdrop, true);

	BuildNewProjectModal();
	RebuildRecentProjectsList();

	UI::MarkNoSerialization(projectHubRoot, true);
}

void Editor::ResizeProjectHub(F32 winW, F32 winH)
{
	const F32 hubColW = Math::Clamp(winW - 64.0f, 360.0f, 860.0f);
	const F32 hubColH = Math::Max(220.0f, winH - 72.0f);
	const F32 hubColX = (winW - hubColW) * 0.5f;
	UI::SetRectPixels(hubColumn, hubColX, 36.0f, hubColW, hubColH);
	UI::SetRectPixels(hubHeader, 0.0f, 0.0f, hubColW, 48.0f);
	UI::SetRectPixels(hubListBackdrop, 0.0f, 64.0f, hubColW, Math::Max(120.0f, hubColH - 64.0f));
	hubListDirty = true;

	if (newProjectCard.Valid() && Registry::IsAlive(newProjectCard.Id()))
	{
		const F32 cardW = Math::Clamp(winW - 32.0f, 320.0f, 540.0f);
		const F32 cardH = 296.0f;
		UI::SetRectPixels(newProjectCard, (winW - cardW) * 0.5f, (winH - cardH) * 0.5f, cardW, cardH);
	}
}

void Editor::HideNewProjectModal()
{
	if (newProjectModalRoot.Valid() && Registry::IsAlive(newProjectModalRoot.Id()))
	{
		UI::SetHidden(newProjectModalRoot, true);
	}
}

void Editor::BuildNewProjectModal()
{
	newProjectModalRoot = UI::CreatePanel({ { 0_px, 0_px }, { 100_vw, 100_vh } }, { 0.0f, 0.0f, 0.0f, 0.65f }, projectHubRoot);

	Vector2 vp = UI::WindowSize();
	F32 cardW = Math::Clamp(vp.x - 32.0f, 320.0f, 540.0f);
	F32 cardH = 296.0f;

	newProjectCard = UI::CreatePanel(
		{ { (vp.x - cardW) * 0.5f, (vp.y - cardH) * 0.5f }, { cardW, cardH } },
		EditorTheme::SurfaceAlt, newProjectModalRoot
	);
	UI::SetBorder(newProjectCard, 1.0f, EditorTheme::BorderSubtle, 8.0f);

	Entity title = UI::CreateText({ { 20_px, 16_px }, { 100_pw, 28_px }, { 0.0f, 0.0f }, 0_px, 40_px, 0_px, 0_px },
		"Create New Project", 21_px, false, false, EditorTheme::TextPrimary, newProjectCard);
	title.AddComponent<UIIgnoreHitTest>();

	auto ConfirmCreateProject = []() {
		const String& name = Registry::GetComponent<UITextInput>(newProjectNameInput.Id()).text;
		const String& dir = Registry::GetComponent<UITextInput>(newProjectDirInput.Id()).text;
		UIText& errText = Registry::GetComponent<UIText>(hubErrorText.Id());

		Path parentDir(dir.View());

		if (!EditorUI::IsValidFileName(name)) { errText.text = "Project name contains invalid characters."; }
		else if (dir.Empty() || !FileSystem::IsDirectory(parentDir)) { errText.text = "Parent folder does not exist."; }
		else if (FileSystem::Exists(parentDir / name / (name + ".proj"))) { errText.text = "A project with that name already exists there."; }
		else
		{
			errText.text.Clear();
			UI::ClearFocus();
			UI::SetHidden(newProjectModalRoot, true);
			ProjectManager::RequestCreate(parentDir, name);
		}
	};

	Entity nameLbl = UI::CreateText({ { 20_px, 56_px }, { 100_pw, 20_px }, { 0.0f, 0.0f }, 0_px, 40_px, 0_px, 0_px },
		"Project Name", 14_px, false, false, EditorTheme::TextMuted, newProjectCard);
	nameLbl.AddComponent<UIIgnoreHitTest>();

	newProjectNameInput = UI::CreateTextInput({ { 20_px, 80_px }, { 100_pw, 36_px }, { 0.0f, 0.0f }, 0_px, 40_px, 0_px, 0_px }, {}, [ConfirmCreateProject](const String&) { ConfirmCreateProject(); }, newProjectCard, true);

	Entity dirLbl = UI::CreateText({ { 20_px, 128_px }, { 100_pw, 20_px }, { 0.0f, 0.0f }, 0_px, 40_px, 0_px, 0_px },
		"Parent Folder", 14_px, false, false, EditorTheme::TextMuted, newProjectCard);
	dirLbl.AddComponent<UIIgnoreHitTest>();

	newProjectDirInput = UI::CreateTextInput({ { 20_px, 152_px }, { 100_pw, 36_px }, { 0.0f, 0.0f }, 0_px, 136_px, 0_px, 0_px }, {}, [ConfirmCreateProject](const String&) { ConfirmCreateProject(); }, newProjectCard, true);

	UI::CreateButton(
		{ { -108_px, 152_px }, { 88_px, 36_px }, { 1.0f, 0.0f } },
		"Browse",
		[]() {
		Path folder = Platform::PickFolderDialog();
		if (!folder.Empty())
		{
			UI::SetTextInputText(newProjectDirInput, folder.Str());
		}
	},
		EditorTheme::ButtonIdle,
		newProjectCard,
		true,
		true
	);

	hubErrorText = UI::CreateText({ { 20_px, 198_px }, { 100_pw, 22_px }, { 0.0f, 0.0f }, 0_px, 40_px, 0_px, 0_px },
		"", 14_px, false, true, { 0.95f, 0.38f, 0.38f, 1.0f }, newProjectCard);
	hubErrorText.AddComponent<UIIgnoreHitTest>();

	UI::CreateButton({ { -244_px, 240_px }, { 108_px, 36_px }, { 1.0f, 0.0f } }, "Create", ConfirmCreateProject, EditorTheme::PlayActive, newProjectCard, true, true);

	UI::CreateButton(
		{ { -128_px, 240_px }, { 108_px, 36_px }, { 1.0f, 0.0f } },
		"Cancel",
		[]() {
		UI::ClearFocus();
		UI::SetHidden(newProjectModalRoot, true);
	},
		EditorTheme::ButtonIdle,
		newProjectCard,
		true,
		true
	);

	UI::BringWindowToFront(newProjectModalRoot.Id());
	UI::SetHidden(newProjectModalRoot, true);
}

void Editor::RebuildRecentProjectsList()
{
	UI::DestroyChildren(hubRecentScroll.content);
	hubListDirty = false;

	const Vector<RecentProjectEntry>& recents = RecentProjects::Entries();

	if (recents.Empty())
	{
		Entity emptyLabel = UI::CreateText(
			{ { 20_px, 20_px }, { 100_pw, 40_px }, { 0.0f, 0.0f }, 0_px, 40_px, 0_px, 0_px },
			"No recent projects yet. Create a new project or open an existing .proj file.",
			16_px, true, false, EditorTheme::TextMuted, hubRecentScroll.content
		);
		emptyLabel.AddComponent<UIIgnoreHitTest>();
		UI::MarkNoSerialization(hubRecentScroll.content, true);
		return;
	}

	constexpr F32 RowHeight = 68.0f;
	constexpr F32 RowSpacing = 8.0f;
	F32 currentY = 6.0f;

	for (U32 i = 0; i < (U32)recents.Size(); ++i)
	{
		const RecentProjectEntry& entry = recents[i];
		const Path projPath = entry.projFilePath;

		Color rowBg = entry.existsOnDisk ? EditorTheme::SurfaceAlt : Color{ 0.16f, 0.13f, 0.14f, 1.0f };
		Entity row = UI::CreatePanel(
			{ { 12_px, currentY }, { 100_pw, RowHeight }, { 0.0f, 0.0f }, 0_px, 28_px, 0_px, 0_px },
			rowBg, hubRecentScroll.content
		);
		UI::SetBorder(row, 1.0f, EditorTheme::BorderSubtle, 6.0f);

		Color nameColor = entry.existsOnDisk ? EditorTheme::TextPrimary : Color{ 0.56f, 0.52f, 0.54f, 1.0f };

		UI::CreateText({ { 14_px, 10_px }, { 100_pw, 24_px }, { 0.0f, 0.0f }, 0_px, 260_px, 0_px, 0_px },
			entry.name, 18_px, false, true, nameColor, row).AddComponent<UIIgnoreHitTest>();

		UI::CreateText({ { 14_px, 38_px }, { 100_pw, 20_px }, { 0.0f, 0.0f }, 0_px, 260_px, 0_px, 0_px },
			entry.projFilePath.Str(), 13_px, false, true, EditorTheme::TextMuted, row).AddComponent<UIIgnoreHitTest>();

		String statusText = entry.existsOnDisk ? FormatRelativeTime(entry.lastOpenedUnix) : "Missing";
		Entity timeLbl = UI::CreateText({ { -258_px, 24_px }, { 80_px, 20_px }, { 1.0f, 0.0f } },
			statusText, 13_px, false, true, entry.existsOnDisk ? EditorTheme::TextMuted : Color{ 0.88f, 0.36f, 0.36f, 1.0f }, row);
		timeLbl.GetComponent<UIText>().alignment = TextAlignment::Right;
		timeLbl.AddComponent<UIIgnoreHitTest>();

		if (entry.existsOnDisk)
		{
			UI::CreateButton(
				{ { -166_px, 16_px }, { 72_px, 36_px }, { 1.0f, 0.0f } },
				"Open",
				[projPath]() {
				ProjectManager::RequestOpen(projPath);
			},
				EditorTheme::ButtonActive,
				row,
				true,
				true
			);
		}

		UI::CreateButton(
			{ { -86_px, 16_px }, { 76_px, 36_px }, { 1.0f, 0.0f } },
			"Remove",
			[projPath]() {
			RecentProjects::Remove(projPath);
			hubListDirty = true;
		},
			{ 0.35f, 0.21f, 0.22f, 1.0f },
			row,
			true,
			true
		);

		currentY += RowHeight + RowSpacing;
	}

	UI::MarkNoSerialization(hubRecentScroll.content, true);
}

void Editor::OnShaderReloaded(const ShaderReloadedEvent& ev)
{
	SetStatusToast("Hot-reloaded shader: " + ev.virtualPath, false, 3.0);
}

void Editor::OnUILayoutReloaded(const UILayoutReloadedEvent& ev)
{
	SetStatusToast("Hot-reloaded UI layout: " + ev.virtualPath, false, 3.0);
}

void Editor::OpenPostProcessModal()
{
	if (!ProjectManager::HasActiveProject()) { return; }
	EditorModalManager::Open(EditorModalId::PostProcess);
}

void Editor::BuildPostProcessModal()
{
	EditorUI::SaveScrollOffset(postProcessScrollViewport, savedPostProcessScrollY);
	postProcessScrollViewport = {};
	if (!ProjectManager::HasActiveProject()) { EditorModalManager::Close(); return; }

	RenderGraph::RefreshAllShaderReflection();

	EditorUI::ModalFrame mf = EditorUI::BeginModal(EditorModalManager::Backdrop(), "Post-Process & Render Graph", 440.0f, 640.0f, 380.0f, 640.0f, 18.0f, 19.0f, 48.0f);
	Entity postProcessCard = mf.card;
	const F32 cardW = mf.cardW;
	const F32 cardH = mf.cardH;
	const F32 pad = mf.pad;
	const F32 innerW = mf.innerW;

	UI::CreateCheckbox({ { cardW - pad - 110.0f, 17_px }, { 18_px, 18_px } }, "Enabled", RenderGraph::IsEnabled(), [](bool checked) {
		RenderGraph::SetEnabled(checked);
	}, postProcessCard, true);

	F32 topY = 48.0f;
	Entity presetLbl = UI::CreateText({ { pad, topY }, { innerW, 16_px } }, "ADD BUILT-IN EFFECT", 11_px, false, false, EditorTheme::TextMuted, postProcessCard);
	presetLbl.AddComponent<UIIgnoreHitTest>();
	topY += 18.0f;

	struct PresetDef { const char* label; const char* shader; F32 intensity; Vector4 p0; Vector4 p1; };
	constexpr PresetDef kPresets[] = {
		{ "+ Bloom",       "engine://shaders/postprocess/bloom.slang",                0.75f, { 0.62f, 0.30f, 14.0f, 1.20f }, { 1.0f, 1.0f, 1.0f, 0.0f } },
		{ "+ Water",       "engine://shaders/postprocess/water.slang",                1.00f, { 0.72f, 0.007f, 24.0f, 2.2f }, { 0.07f, 0.26f, 0.34f, 0.48f } },
		{ "+ Ripple",      "engine://shaders/postprocess/ripple.slang",               1.00f, { 0.50f, 0.50f, 0.0f, 0.07f },  { 0.035f, 0.35f, 0.40f, 1.0f } },
		{ "+ Cave Fog",    "engine://shaders/postprocess/cave_fog.slang",             0.75f, { 0.32f, 0.55f, 0.35f, 0.40f }, { 0.09f, 0.15f, 0.22f, 0.65f } },
		{ "+ God Rays",    "engine://shaders/postprocess/god_rays.slang",             0.60f, { 0.50f, 0.08f, 0.85f, 0.94f }, { 1.0f, 0.92f, 0.76f, 0.42f } },
		{ "+ Vignette",    "engine://shaders/postprocess/vignette.slang",             0.65f, { 0.78f, 0.45f, 0.0f, 0.0f },   { 0.0f, 0.0f, 0.0f, 0.0f } },
		{ "+ Color Grade", "engine://shaders/postprocess/color_grade.slang",          1.00f, { 1.00f, 1.00f, 1.00f, 1.0f },  { 1.0f, 1.0f, 1.0f, 0.0f } },
		{ "+ Chromatic",   "engine://shaders/postprocess/chromatic_aberration.slang", 0.80f, { 3.0f, 0.0f, 0.0f, 0.0f },     { 0.0f, 0.0f, 0.0f, 0.0f } },
		{ "+ CRT",         "engine://shaders/postprocess/crt.slang",                  0.75f, { 240.0f, 0.06f, 0.25f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } },
	};
	constexpr U32 kCols = 3;
	const F32 pGap = 6.0f;
	const F32 pW = (innerW - pGap * static_cast<F32>(kCols - 1)) / static_cast<F32>(kCols);
	const U32 presetCount = CountOf32(kPresets);
	const U32 rowCount = (presetCount + kCols - 1) / kCols;
	for (U32 pi = 0; pi < presetCount; ++pi)
	{
		const PresetDef p = kPresets[pi];
		const U32 col = pi % kCols;
		const U32 row = pi / kCols;
		UI::CreateButton(
			{ { pad + (pW + pGap) * (F32)col, topY + (F32)row * 30.0f }, { pW, 25_px } },
			p.label,
			[p]() {
			const char* cleanName = p.label + 2;
			if (RenderGraph::AddPostProcess(cleanName, p.shader, p.intensity, p.p0, p.p1, true) != U32_MAX)
			{
				RenderGraph::SaveProjectConfig();
				EditorModalManager::MarkDirty(EditorModalId::PostProcess);
			}
			else
			{
				SetStatusToast("Failed to load post-process shader.", true);
			}
		},
			EditorTheme::ButtonIdle,
			postProcessCard,
			true,
			true
		);
	}
	topY += (F32)rowCount * 30.0f + 4.0f;

	Entity customLbl = UI::CreateText({ { pad, topY }, { innerW, 16_px } }, "CUSTOM SHADER (assets://shaders/*.slang — auto hot-reloads on save)", 11_px, false, false, EditorTheme::TextMuted, postProcessCard);
	customLbl.AddComponent<UIIgnoreHitTest>();
	topY += 18.0f;

	const F32 addBtnW = 136.0f;
	Entity customNameIn = UI::CreateTextInput({ { pad, topY }, { innerW - addBtnW - 8.0f, 28_px } }, postProcessCard, true);
	UI::SetTextInputText(customNameIn, "my_post_effect", "shader_name");

	UI::CreateButton(
		{ { pad + innerW - addBtnW, topY }, { addBtnW, 28_px } },
		"+ Create & Add",
		[customNameIn]() {
		if (!Registry::IsAlive(customNameIn.Id())) { return; }
		String name = Registry::GetComponent<UITextInput>(customNameIn.Id()).text;
		if (name.Empty()) { name = "custom_post"; }
		String virtualPath;
		if (RenderGraph::CreateCustomShaderTemplate(name.View(), virtualPath))
		{
			if (RenderGraph::AddPostProcess(name.View(), virtualPath.View(), 1.0f) != U32_MAX)
			{
				RenderGraph::SaveProjectConfig();
				SetStatusToast("Created & added '" + virtualPath + "'. Edit & save to hot-reload!");
				Path resolved = FileIO::ResolvePath(virtualPath);
				if (!resolved.Empty()) { Platform::OpenPathInExplorer(resolved); }
				EditorModalManager::MarkDirty(EditorModalId::PostProcess);
			}
			else
			{
				SetStatusToast("Failed to compile custom shader. Check console.", true);
			}
		}
		else
		{
			SetStatusToast("Failed to create shader template.", true);
		}
	},
		EditorTheme::PlayActive,
		postProcessCard,
		true,
		true
	);
	topY += 38.0f;

	const F32 footerH = 48.0f;
	const F32 listH = Math::Max(100.0f, cardH - topY - footerH - 8.0f);
	Entity listBox = UI::CreatePanel({ { pad, topY }, { innerW, listH } }, EditorTheme::Surface, postProcessCard);
	UI::SetBorder(listBox, 1.0f, EditorTheme::BorderSubtle, 4.0f);

	ScrollAreaEntities scroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, listBox, true);
	postProcessScrollViewport = scroll.viewport;

	const F32 sPad = 8.0f;
	const F32 sW = innerW - sPad * 2.0f - 12.0f;
	F32 sy = 6.0f;

	Vector<PostProcessPass>& passes = RenderGraph::PostProcessPasses();
	if (passes.Empty())
	{
		Entity emptyTxt = UI::CreateText(
			{ { sPad, sy + 10.0f }, { sW, 44_px } },
			"No post-process effects active.\nAdd a built-in effect or create a custom Slang shader above.",
			12_px, true, false, EditorTheme::TextMuted, scroll.content
		);
		emptyTxt.AddComponent<UIIgnoreHitTest>();
		sy += 56.0f;
	}
	else
	{
		for (U32 i = 0; i < static_cast<U32>(passes.Size()); ++i)
		{
			PostProcessPass& pass = passes[i];
			const U32 passId = pass.id;

			CollapsibleSectionEntities sec = UI::CreateCollapsibleSection(
				{ { sPad, sy }, { sW, 26_px } },
				String(FORMAT, i + 1, ". ", pass.name),
				scroll.content,
				false,
				false,
				pass.enabled ? Color{ 0.30f, 0.58f, 0.90f, 1.0f } : Color{ 0.35f, 0.35f, 0.40f, 1.0f },
				true
			);

			UI::CreateButton(
				{ { sW - 118.0f, 3_px }, { 38_px, 20_px } },
				pass.enabled ? "On" : "Off",
				[passId]() {
				if (PostProcessPass* p = RenderGraph::GetPostProcess(passId))
				{
					p->enabled = !p->enabled;
					EditorModalManager::MarkDirty(EditorModalId::PostProcess);
				}
			},
				pass.enabled ? EditorTheme::PlayActive : EditorTheme::ButtonIdle,
				sec.header,
				true,
				true
			);

			UI::CreateButton(
				{ { sW - 76.0f, 3_px }, { 22_px, 20_px } },
				"^",
				[passId]() {
				if (RenderGraph::MovePostProcess(passId, -1)) { EditorModalManager::MarkDirty(EditorModalId::PostProcess); }
			},
				EditorTheme::ButtonIdle,
				sec.header,
				true,
				true
			);

			UI::CreateButton(
				{ { sW - 50.0f, 3_px }, { 22_px, 20_px } },
				"v",
				[passId]() {
				if (RenderGraph::MovePostProcess(passId, 1)) { EditorModalManager::MarkDirty(EditorModalId::PostProcess); }
			},
				EditorTheme::ButtonIdle,
				sec.header,
				true,
				true
			);

			UI::CreateButton(
				{ { sW - 24.0f, 3_px }, { 20_px, 20_px } },
				"x",
				[passId]() {
				RenderGraph::RemovePostProcess(passId);
				EditorModalManager::MarkDirty(EditorModalId::PostProcess);
			},
				{ 0.36f, 0.20f, 0.22f, 1.0f },
				sec.header,
				true,
				true
			);

			const F32 bPad = 8.0f;
			const F32 bW = sW - bPad * 2.0f;
			F32 by = 6.0f;

			const bool hasReflected = !pass.reflectedParams.Empty();
			const F32 headerBtnRight = hasReflected ? 106.0f : 54.0f;
			Entity pathTxt = UI::CreateText({ { bPad, by }, { bW - headerBtnRight, 18_px } }, pass.shaderPath, 11_px, false, true, EditorTheme::TextMuted, sec.body);
			pathTxt.AddComponent<UIIgnoreHitTest>();

			if (hasReflected)
			{
				UI::CreateButton(
					{ { bPad + bW - 102.0f, by - 2.0f }, { 48_px, 20_px } },
					"Reset",
					[passId]() {
					RenderGraph::ResetPostProcessToDefaults(passId);
					EditorModalManager::MarkDirty(EditorModalId::PostProcess);
				},
					EditorTheme::ButtonIdle,
					sec.body,
					true,
					true
				);
			}

			String shPathCopy = pass.shaderPath;
			UI::CreateButton({ { bPad + bW - 50.0f, by - 2.0f }, { 50_px, 20_px } }, "Edit", [shPathCopy]() {
				Path p = FileIO::ResolvePath(shPathCopy);
				if (!p.Empty()) { Platform::OpenPathInExplorer(p); }
			}, EditorTheme::ButtonIdle, sec.body, true, true);
			by += 24.0f;

			if (hasReflected)
			{
				bool hasIntensityParam = false;
				for (const ShaderParamDesc& rp : pass.reflectedParams)
				{
					if (rp.slot == ShaderParamSlot::Intensity) { hasIntensityParam = true; break; }
				}

				UIPropertyLayout pl{};
				pl.parent = sec.body;
				pl.x = bPad;
				pl.y = by;
				pl.width = bW;
				pl.labelWidth = 122.0f;
				pl.noSerialization = true;

				if (!hasIntensityParam)
				{
					UI::FloatField(pl, "Intensity", pass.intensity, String(FORMAT, "PP_Int_", i),
						[passId](F32 v) { RenderGraph::SetPostProcessIntensity(passId, v); },
						{ .dragSpeed = 0.02f, .decimals = 2, .fixedControlWidth = 86.0f });
				}

				for (U32 pi = 0; pi < static_cast<U32>(pass.reflectedParams.Size()); ++pi)
				{
					const ShaderParamDesc& rp = pass.reflectedParams[pi];
					const ShaderParamSlot slot = rp.slot;
					const U8 compStart = rp.componentStart;
					const String key(FORMAT, "PP_R_", i, "_", pi);

					auto ReadComp = [&](U8 offset) -> F32 {
						if (slot == ShaderParamSlot::Intensity) { return pass.intensity; }
						const Vector4& src = (slot == ShaderParamSlot::Params0) ? pass.params0 : pass.params1;
						return src[compStart + offset];
					};

					UIFieldOpts fOpts{};
					fOpts.labelColor = EditorTheme::TextPrimary;
					fOpts.dragSpeed = Math::Max(0.001f, rp.step * 0.25f);
					fOpts.decimals = (rp.step < 0.01f) ? 3 : 2;
					fOpts.hasRange = rp.hasRange;
					fOpts.minVal = rp.minValue;
					fOpts.maxVal = rp.maxValue;

					if (rp.type == ShaderParamType::Float)
					{
						fOpts.fixedControlWidth = 92.0f;
						UI::FloatField(pl, rp.label, ReadComp(0), key, [passId, slot, compStart](F32 v) {
							if (PostProcessPass* p = RenderGraph::GetPostProcess(passId))
							{
								if (slot == ShaderParamSlot::Intensity) { p->intensity = v; }
								else if (slot == ShaderParamSlot::Params0) { p->params0[compStart] = v; }
								else { p->params1[compStart] = v; }
							}
						}, fOpts);
					}
					else if (rp.type == ShaderParamType::Vec2)
					{
						UI::Vec2Field(pl, rp.label, { ReadComp(0), ReadComp(1) }, key, [passId, slot, compStart](const Vector2& v) {
							if (PostProcessPass* p = RenderGraph::GetPostProcess(passId))
							{
								Vector4& dst = (slot == ShaderParamSlot::Params0) ? p->params0 : p->params1;
								dst[compStart + 0] = v.x;
								dst[compStart + 1] = v.y;
							}
						}, fOpts);
					}
					else if (rp.type == ShaderParamType::Color3)
					{
						fOpts.dragSpeed = 0.008f;
						const Color initCol{ ReadComp(0), ReadComp(1), ReadComp(2), 1.0f };
						UI::ColorField(pl, rp.label, initCol, false, key, [passId, slot, compStart](const Color& c) {
							if (PostProcessPass* p = RenderGraph::GetPostProcess(passId))
							{
								Vector4& dst = (slot == ShaderParamSlot::Params0) ? p->params0 : p->params1;
								dst[compStart + 0] = c.r;
								dst[compStart + 1] = c.g;
								dst[compStart + 2] = c.b;
							}
						}, fOpts);
					}
					else if (rp.type == ShaderParamType::Bool)
					{
						UI::BoolField(pl, rp.label, ReadComp(0) > 0.5f, key, [passId, slot, compStart](bool checked) {
							if (PostProcessPass* p = RenderGraph::GetPostProcess(passId))
							{
								const F32 val = checked ? 1.0f : 0.0f;
								if (slot == ShaderParamSlot::Intensity) { p->intensity = val; }
								else if (slot == ShaderParamSlot::Params0) { p->params0[compStart] = val; }
								else { p->params1[compStart] = val; }
							}
						}, fOpts);
					}
				}
				by = pl.y + 4.0f;
			}
			else
			{
				UIPropertyLayout pl{};
				pl.parent = sec.body;
				pl.x = bPad;
				pl.y = by;
				pl.width = bW;
				pl.labelWidth = 60.0f;
				pl.noSerialization = true;

				UI::FloatField(pl, "Intensity", pass.intensity, String(FORMAT, "PP_Int_", i),
					[passId](F32 v) { RenderGraph::SetPostProcessIntensity(passId, v); },
					{ .dragSpeed = 0.02f, .decimals = 2, .fixedControlWidth = 76.0f });

				UI::Vec4Field(pl, "Params 0", pass.params0, String(FORMAT, "PP_P0_", i),
					[passId](const Vector4& v) {
						if (PostProcessPass* p = RenderGraph::GetPostProcess(passId)) { p->params0 = v; }
					});

				UI::Vec4Field(pl, "Params 1", pass.params1, String(FORMAT, "PP_P1_", i),
					[passId](const Vector4& v) {
						if (PostProcessPass* p = RenderGraph::GetPostProcess(passId)) { p->params1 = v; }
					});

				by = pl.y + 2.0f;
			}

			Registry::GetComponent<UIRect>(sec.body.Id()).size.y = UIValue(by);
			sy += 26.0f + by + 8.0f;
		}
	}

	UI::CreateContainer({ { sPad, sy }, { sW, 10_px } }, scroll.content).AddComponent<UIIgnoreHitTest>();

	EditorUI::RestoreScrollOffset(scroll.viewport, savedPostProcessScrollY);

	const F32 footY = cardH - footerH + 8.0f;
	const ShaderCacheStats stats = Shader::CacheStats();
	Entity cacheTxt = UI::CreateText(
		{ { pad, footY + 6.0f }, { 190_px, 20_px } },
		String(FORMAT, "Shader Cache: ", stats.hits, " hit / ", stats.misses, " miss"),
		11_px, false, true, EditorTheme::TextMuted, postProcessCard
	);
	cacheTxt.AddComponent<UIIgnoreHitTest>();

	UI::CreateButton(
		{ { cardW - pad - 314.0f, footY }, { 96_px, 32_px } },
		"Clear Cache",
		[]() {
		Shader::ClearDiskCache();
		SetStatusToast("Cleared disk shader cache.");
		EditorModalManager::MarkDirty(EditorModalId::PostProcess);
	},
		EditorTheme::ButtonIdle,
		postProcessCard,
		true,
		true
	);

	UI::CreateButton(
		{ { cardW - pad - 210.0f, footY }, { 102_px, 32_px } },
		"Save Stack",
		[]() {
		if (RenderGraph::SaveProjectConfig())
		{
			SetStatusToast("Saved post-process stack to config/postprocess.cfg.");
		}
		else
		{
			SetStatusToast("Failed to save post-process config.", true);
		}
	},
		EditorTheme::PlayActive,
		postProcessCard,
		true,
		true
	);

	UI::CreateButton(
		{ { cardW - pad - 100.0f, footY }, { 100_px, 32_px } },
		"Close",
		[]() {
		UI::ClearFocus();
		EditorModalManager::Close();
	},
		EditorTheme::ButtonIdle,
		postProcessCard,
		true,
		true
	);

}

enum class InputCaptureTargetKind : U8
{
	None = 0,
	ActionAdd,
	ActionReplace,
	AxisButtonAdd,
	AxisButtonReplace,
	AxisStickAdd,
	AxisStickReplace
};

struct InputMapCaptureTarget
{
	InputCaptureTargetKind kind = InputCaptureTargetKind::None;
	String name;
	U32 bindingIndex = 0;
	F32 scale = 1.0f;
};

static InputMapCaptureTarget gInputCaptureTarget{};

void Editor::OpenInputMapModal()
{
	if (!ProjectManager::HasActiveProject()) { return; }
	if (Input::IsRebindCaptureActive()) { Input::CancelRebindCapture(); }
	gInputCaptureTarget = {};
	savedInputMapScrollY = 0.0f;
	EditorModalManager::Open(EditorModalId::InputMap);
}

void Editor::PollInputMapCapture()
{
	if (gInputCaptureTarget.kind == InputCaptureTargetKind::None) { return; }

	InputCaptureResult res{};
	if (!Input::PollRebindCapture(res)) { return; }

	const InputMapCaptureTarget target = gInputCaptureTarget;
	gInputCaptureTarget = {};

	if (res.captured)
	{
		switch (target.kind)
		{
		case InputCaptureTargetKind::ActionAdd:
			if (!res.isAxis) { Input::BindAction(target.name.View(), res.button); }
			break;
		case InputCaptureTargetKind::ActionReplace:
			if (!res.isAxis) { Input::ReplaceActionBinding(target.name.View(), target.bindingIndex, res.button); }
			break;
		case InputCaptureTargetKind::AxisButtonAdd:
			if (!res.isAxis) { Input::BindAxis(target.name.View(), res.button, target.scale); }
			break;
		case InputCaptureTargetKind::AxisButtonReplace:
			if (!res.isAxis) { Input::ReplaceAxisButtonBinding(target.name.View(), target.bindingIndex, res.button, target.scale); }
			break;
		case InputCaptureTargetKind::AxisStickAdd:
			if (res.isAxis) { Input::BindAxis(target.name.View(), res.axis, target.scale); }
			break;
		case InputCaptureTargetKind::AxisStickReplace:
			if (res.isAxis) { Input::ReplaceAxisStickBinding(target.name.View(), target.bindingIndex, res.axis, target.scale); }
			break;
		default:
			break;
		}
	}

	EditorModalManager::MarkDirty(EditorModalId::InputMap);
}

void Editor::BuildInputMapModal()
{
	EditorUI::SaveScrollOffset(inputMapScrollViewport, savedInputMapScrollY);

	EditorUI::ModalFrame mf = EditorUI::BeginModal(EditorModalManager::Backdrop(), "Input Map (Project Defaults)", 520.0f, 700.0f, 400.0f, 680.0f, 18.0f, 18.0f, 56.0f);
	Entity inputMapCard = mf.card;
	const F32 cardW = mf.cardW;
	const F32 cardH = mf.cardH;
	const F32 pad = mf.pad;
	const F32 innerW = mf.innerW;

	UI::CreateLabel({ { pad, 38.0f }, { innerW, 18_px } },
		"Configure default actions & axes saved to config/input.cfg. Click any binding to rebind interactively.",
		11.0f, EditorTheme::TextMuted, inputMapCard, false, false, true);

	F32 topCursor = 62.0f;

	// Live capture banner when listening for input
	if (gInputCaptureTarget.kind != InputCaptureTargetKind::None && Input::IsRebindCaptureActive())
	{
		Entity banner = UI::CreatePanel({ { pad, topCursor }, { innerW, 30_px } }, { 0.16f, 0.30f, 0.52f, 1.0f }, inputMapCard);
		UI::SetBorder(banner, 1.5f, { 0.38f, 0.68f, 1.0f, 1.0f }, 4.0f);

		const bool wantStick = (gInputCaptureTarget.kind == InputCaptureTargetKind::AxisStickAdd ||
			gInputCaptureTarget.kind == InputCaptureTargetKind::AxisStickReplace);
		String prompt(
			FORMAT,
			"Listening for '", gInputCaptureTarget.name, "' — ",
			wantStick ? "Move a joystick / trigger axis... (Esc to cancel)" : "Press any key, mouse button, or gamepad button... (Esc to cancel)"
		);
		Entity pTxt = UI::CreateText({ { 10_px, 0_px }, { innerW - 84.0f, 30_px } }, prompt, 11_px, false, true, EditorTheme::TextPrimary, banner);
		pTxt.GetComponent<UIText>().verticalCenter = true;
		pTxt.AddComponent<UIIgnoreHitTest>();

		UI::CreateButton(
			{ { innerW - 70.0f, 4_px }, { 62_px, 22_px } },
			"Cancel",
			[]() {
			gInputCaptureTarget = {};
			Input::CancelRebindCapture();
			EditorModalManager::MarkDirty(EditorModalId::InputMap);
		},
			{ 0.45f, 0.22f, 0.22f, 1.0f },
			banner,
			true,
			true
		);
		topCursor += 36.0f;
	}

	// Add Action / Add Axis bar
	const F32 halfRowW = (innerW - 10.0f) * 0.5f;
	Entity addActInput = UI::CreateTextInput({ { pad, topCursor }, { halfRowW - 86.0f, 26_px } }, inputMapCard, true);
	UI::SetTextInputText(addActInput, "", "New action name...");
	UI::CreateButton(
		{ { pad + halfRowW - 82.0f, topCursor }, { 82_px, 26_px } },
		"+ Action",
		[addActInput]() {
		if (!Registry::IsAlive(addActInput.Id())) { return; }
		String name = Registry::GetComponent<UITextInput>(addActInput.Id()).text;
		if (name.Empty()) { return; }
		Input::BindAction(name.View(), ButtonCode::Space);
		Input::ClearActionBindings(name.View());
		EditorModalManager::MarkDirty(EditorModalId::InputMap);
	},
		EditorTheme::ButtonActive,
		inputMapCard,
		true,
		true
	);

	const F32 axBarX = pad + halfRowW + 10.0f;
	Entity addAxInput = UI::CreateTextInput({ { axBarX, topCursor }, { halfRowW - 76.0f, 26_px } }, inputMapCard, true);
	UI::SetTextInputText(addAxInput, "", "New axis name...");
	UI::CreateButton(
		{ { axBarX + halfRowW - 72.0f, topCursor }, { 72_px, 26_px } },
		"+ Axis",
		[addAxInput]() {
		if (!Registry::IsAlive(addAxInput.Id())) { return; }
		String name = Registry::GetComponent<UITextInput>(addAxInput.Id()).text;
		if (name.Empty()) { return; }
		Input::BindAxis(name.View(), ButtonCode::D, 1.0f);
		Input::ClearAxisBindings(name.View());
		EditorModalManager::MarkDirty(EditorModalId::InputMap);
	},
		EditorTheme::ButtonActive,
		inputMapCard,
		true,
		true
	);
	topCursor += 34.0f;

	const F32 footerH = 48.0f;
	const F32 listH = Math::Max(120.0f, cardH - topCursor - footerH - 8.0f);
	Entity listBox = UI::CreatePanel({ { pad, topCursor }, { innerW, listH } }, EditorTheme::Surface, inputMapCard);
	UI::SetBorder(listBox, 1.0f, EditorTheme::BorderSubtle, 4.0f);

	ScrollAreaEntities scroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, listBox, true);
	inputMapScrollViewport = scroll.viewport;

	const F32 sPad = 10.0f;
	const F32 sW = Math::Max(120.0f, innerW - sPad * 2.0f - 14.0f);
	F32 sy = 8.0f;

	// ---- ACTIONS LIST ----
	const Vector<InputActionMap>& actions = Input::GetActionMaps();
	Entity actHdr = UI::CreateText({ { sPad, sy }, { sW, 18_px } }, String(FORMAT, "ACTIONS (", actions.Size(), ")"), 11_px, false, false, { 0.62f, 0.80f, 0.98f, 1.0f }, scroll.content);
	actHdr.AddComponent<UIIgnoreHitTest>();
	sy += 22.0f;

	for (U32 ai = 0; ai < static_cast<U32>(actions.Size()); ++ai)
	{
		const InputActionMap& am = actions[ai];
		const String actName = am.name;

		const U32 bindCount = static_cast<U32>(am.bindings.Size());
		const F32 rowH = 30.0f + static_cast<F32>(Math::Max(1u, (bindCount + 2u) / 3u)) * 28.0f + 6.0f;
		Entity card = UI::CreatePanel({ { sPad, sy }, { sW, rowH } }, EditorTheme::SurfaceAlt, scroll.content);
		UI::SetBorder(card, 1.0f, EditorTheme::BorderSubtle, 4.0f);

		Entity nameTxt = UI::CreateText({ { 10_px, 4_px }, { sW - 110.0f, 22_px } }, actName, 12_px, false, true, EditorTheme::TextPrimary, card);
		nameTxt.GetComponent<UIText>().verticalCenter = true;
		nameTxt.AddComponent<UIIgnoreHitTest>();

		UI::CreateButton(
			{ { sW - 92.0f, 4_px }, { 62_px, 22_px } },
			"+ Bind",
			[actName]() {
			gInputCaptureTarget = { InputCaptureTargetKind::ActionAdd, actName, 0u, 1.0f };
			Input::BeginRebindCapture(true, false, true, true, ButtonCode::Escape);
			EditorModalManager::MarkDirty(EditorModalId::InputMap);
		},
			EditorTheme::ButtonIdle,
			card,
			true,
			true
		);

		UI::CreateButton(
			{ { sW - 26.0f, 4_px }, { 22_px, 22_px } },
			"x",
			[actName]() {
			Input::RemoveAction(actName.View());
			EditorModalManager::MarkDirty(EditorModalId::InputMap);
		},
			{ 0.42f, 0.20f, 0.22f, 1.0f },
			card,
			true,
			true
		);

		if (bindCount == 0)
		{
			Entity noneTxt = UI::CreateText({ { 10_px, 30_px }, { sW - 20.0f, 22_px } }, "(Unbound — click '+ Bind' to assign a key or button)", 10_px, false, true, EditorTheme::TextMuted, card);
			noneTxt.GetComponent<UIText>().verticalCenter = true;
			noneTxt.AddComponent<UIIgnoreHitTest>();
		}
		else
		{
			const F32 chipGap = 6.0f;
			const F32 chipW = (sW - 20.0f - chipGap * 2.0f) / 3.0f;
			for (U32 bi = 0; bi < bindCount; ++bi)
			{
				const U32 colIdx = bi % 3u;
				const U32 rowIdx = bi / 3u;
				const F32 cx = 10.0f + static_cast<F32>(colIdx) * (chipW + chipGap);
				const F32 cy = 30.0f + static_cast<F32>(rowIdx) * 28.0f;
				const ButtonCode code = am.bindings[bi];

				UI::CreateButton(
					{ { cx, cy }, { chipW - 22.0f, 22_px } },
					String(Input::ButtonCodeToName(code)),
					[actName, bi]() {
					gInputCaptureTarget = { InputCaptureTargetKind::ActionReplace, actName, bi, 1.0f };
					Input::BeginRebindCapture(true, false, true, true, ButtonCode::Escape);
					EditorModalManager::MarkDirty(EditorModalId::InputMap);
				},
					{ 0.16f, 0.19f, 0.25f, 1.0f },
					card,
					true,
					true
				);

				UI::CreateButton(
					{ { cx + chipW - 20.0f, cy }, { 20_px, 22_px } },
					"x",
					[actName, code]() {
					Input::UnbindAction(actName.View(), code);
					EditorModalManager::MarkDirty(EditorModalId::InputMap);
				},
					{ 0.34f, 0.18f, 0.20f, 1.0f },
					card,
					true,
					true
				);
			}
		}

		sy += rowH + 6.0f;
	}

	sy += 6.0f;

	// ---- AXES LIST ----
	const Vector<InputAxisMap>& axes = Input::GetAxisMaps();
	Entity axHdr = UI::CreateText({ { sPad, sy }, { sW, 18_px } }, String(FORMAT, "AXES (", axes.Size(), ")"), 11_px, false, false, { 0.56f, 0.88f, 0.72f, 1.0f }, scroll.content);
	axHdr.AddComponent<UIIgnoreHitTest>();
	sy += 22.0f;

	for (U32 xi = 0; xi < static_cast<U32>(axes.Size()); ++xi)
	{
		const InputAxisMap& ax = axes[xi];
		const String axName = ax.name;

		const U32 totalItems = static_cast<U32>(ax.buttonBindings.Size() + ax.axisBindings.Size());
		const F32 rowH = 30.0f + static_cast<F32>(Math::Max(1u, (totalItems + 1u) / 2u)) * 28.0f + 6.0f;
		Entity card = UI::CreatePanel({ { sPad, sy }, { sW, rowH } }, EditorTheme::SurfaceAlt, scroll.content);
		UI::SetBorder(card, 1.0f, EditorTheme::BorderSubtle, 4.0f);

		Entity nameTxt = UI::CreateText({ { 10_px, 4_px }, { sW - 246.0f, 22_px } }, axName, 12_px, false, true, EditorTheme::TextPrimary, card);
		nameTxt.GetComponent<UIText>().verticalCenter = true;
		nameTxt.AddComponent<UIIgnoreHitTest>();

		UI::CreateButton(
			{ { sW - 236.0f, 4_px }, { 68_px, 22_px } },
			"+ Key -1",
			[axName]() {
			gInputCaptureTarget = { InputCaptureTargetKind::AxisButtonAdd, axName, 0u, -1.0f };
			Input::BeginRebindCapture(true, false, true, true, ButtonCode::Escape);
			EditorModalManager::MarkDirty(EditorModalId::InputMap);
		},
			EditorTheme::ButtonIdle,
			card,
			true,
			true
		);

		UI::CreateButton(
			{ { sW - 164.0f, 4_px }, { 68_px, 22_px } },
			"+ Key +1",
			[axName]() {
			gInputCaptureTarget = { InputCaptureTargetKind::AxisButtonAdd, axName, 0u, 1.0f };
			Input::BeginRebindCapture(true, false, true, true, ButtonCode::Escape);
			EditorModalManager::MarkDirty(EditorModalId::InputMap);
		},
			EditorTheme::ButtonIdle,
			card,
			true,
			true
		);

		UI::CreateButton(
			{ { sW - 92.0f, 4_px }, { 62_px, 22_px } },
			"+ Stick",
			[axName]() {
			gInputCaptureTarget = { InputCaptureTargetKind::AxisStickAdd, axName, 0u, 1.0f };
			Input::BeginRebindCapture(false, true, false, true, ButtonCode::Escape);
			EditorModalManager::MarkDirty(EditorModalId::InputMap);
		},
			EditorTheme::ButtonIdle,
			card,
			true,
			true
		);

		UI::CreateButton(
			{ { sW - 26.0f, 4_px }, { 22_px, 22_px } },
			"x",
			[axName]() {
			Input::RemoveAxis(axName.View());
			EditorModalManager::MarkDirty(EditorModalId::InputMap);
		},
			{ 0.42f, 0.20f, 0.22f, 1.0f },
			card,
			true,
			true
		);

		if (totalItems == 0)
		{
			Entity noneTxt = UI::CreateText({ { 10_px, 30_px }, { sW - 20.0f, 22_px } }, "(Unbound — add a key or stick axis above)", 10_px, false, true, EditorTheme::TextMuted, card);
			noneTxt.GetComponent<UIText>().verticalCenter = true;
			noneTxt.AddComponent<UIIgnoreHitTest>();
		}
		else
		{
			const F32 chipGap = 6.0f;
			const F32 chipW = (sW - 20.0f - chipGap) * 0.5f;
			U32 slot = 0;

			for (U32 bi = 0; bi < static_cast<U32>(ax.buttonBindings.Size()); ++bi)
			{
				const InputAxisButtonBinding& b = ax.buttonBindings[bi];
				const F32 cx = 10.0f + static_cast<F32>(slot % 2u) * (chipW + chipGap);
				const F32 cy = 30.0f + static_cast<F32>(slot / 2u) * 28.0f;
				++slot;

				String lbl(FORMAT, Input::ButtonCodeToName(b.code), " (", b.scale >= 0.0f ? "+" : "", UI::FormatFloat(b.scale, 1), ")");
				F32 curScale = b.scale;
				ButtonCode code = b.code;
				UI::CreateButton({ { cx, cy }, { chipW - 46.0f, 22_px } }, lbl, [axName, bi, curScale]() {
					gInputCaptureTarget = { InputCaptureTargetKind::AxisButtonReplace, axName, bi, curScale };
					Input::BeginRebindCapture(true, false, true, true, ButtonCode::Escape);
					EditorModalManager::MarkDirty(EditorModalId::InputMap);
				}, { 0.16f, 0.19f, 0.25f, 1.0f }, card, true, true);

				UI::CreateButton({ { cx + chipW - 44.0f, cy }, { 22_px, 22_px } }, "+/-", [axName, bi, code, curScale]() {
					Input::ReplaceAxisButtonBinding(axName.View(), bi, code, -curScale);
					EditorModalManager::MarkDirty(EditorModalId::InputMap);
				}, EditorTheme::ButtonIdle, card, true, true);

				UI::CreateButton(
					{ { cx + chipW - 20.0f, cy }, { 20_px, 22_px } },
					"x",
					[axName, code]() {
					Input::UnbindAxisButton(axName.View(), code);
					EditorModalManager::MarkDirty(EditorModalId::InputMap);
				},
					{ 0.34f, 0.18f, 0.20f, 1.0f },
					card,
					true,
					true
				);
			}

			for (U32 si = 0; si < static_cast<U32>(ax.axisBindings.Size()); ++si)
			{
				const InputAxisStickBinding& s = ax.axisBindings[si];
				const F32 cx = 10.0f + static_cast<F32>(slot % 2u) * (chipW + chipGap);
				const F32 cy = 30.0f + static_cast<F32>(slot / 2u) * 28.0f;
				++slot;

				String lbl(FORMAT, "[Axis] ", Input::AxisCodeToName(s.code), " (", s.scale >= 0.0f ? "+" : "", UI::FormatFloat(s.scale, 1), ")");
				F32 curScale = s.scale;
				AxisCode code = s.code;
				UI::CreateButton({ { cx, cy }, { chipW - 46.0f, 22_px } }, lbl, [axName, si, curScale]() {
					gInputCaptureTarget = { InputCaptureTargetKind::AxisStickReplace, axName, si, curScale };
					Input::BeginRebindCapture(false, true, false, true, ButtonCode::Escape);
					EditorModalManager::MarkDirty(EditorModalId::InputMap);
				}, { 0.14f, 0.23f, 0.22f, 1.0f }, card, true, true);

				UI::CreateButton({ { cx + chipW - 44.0f, cy }, { 22_px, 22_px } }, "+/-", [axName, si, code, curScale]() {
					Input::ReplaceAxisStickBinding(axName.View(), si, code, -curScale);
					EditorModalManager::MarkDirty(EditorModalId::InputMap);
				}, EditorTheme::ButtonIdle, card, true, true);

				UI::CreateButton(
					{ { cx + chipW - 20.0f, cy }, { 20_px, 22_px } },
					"x",
					[axName, code]() {
					Input::UnbindAxisStick(axName.View(), code);
					EditorModalManager::MarkDirty(EditorModalId::InputMap);
				},
					{ 0.34f, 0.18f, 0.20f, 1.0f },
					card,
					true,
					true
				);
			}
		}

		sy += rowH + 6.0f;
	}

	UI::CreateContainer({ { sPad, sy }, { sW, 10_px } }, scroll.content).AddComponent<UIIgnoreHitTest>();

	EditorUI::RestoreScrollOffset(scroll.viewport, savedInputMapScrollY);

	// Footer buttons
	const F32 footY = cardH - footerH + 8.0f;

	UI::CreateButton(
		{ { pad, footY }, { 126_px, 32_px } },
		"Reset Built-In",
		[]() {
		gInputCaptureTarget = {};
		if (Input::IsRebindCaptureActive()) { Input::CancelRebindCapture(); }
		Input::SeedBuiltInDefaults();
		SetStatusToast("Restored built-in default input map.");
		EditorModalManager::MarkDirty(EditorModalId::InputMap);
	},
		EditorTheme::ButtonIdle,
		inputMapCard,
		true,
		true
	);

	UI::CreateButton(
		{ { cardW - pad - 226.0f, footY }, { 118_px, 32_px } },
		"Save Defaults",
		[]() {
		if (Input::SaveProjectDefaults("config://input.cfg"))
		{
			SetStatusToast("Saved default inputs to config/input.cfg.");
		}
		else
		{
			SetStatusToast("Failed to save config/input.cfg.", true);
		}
	},
		EditorTheme::PlayActive,
		inputMapCard,
		true,
		true
	);

	UI::CreateButton(
		{ { cardW - pad - 100.0f, footY }, { 100_px, 32_px } },
		"Close",
		[]() {
		gInputCaptureTarget = {};
		if (Input::IsRebindCaptureActive()) { Input::CancelRebindCapture(); }
		UI::ClearFocus();
		EditorModalManager::Close();
	},
		EditorTheme::ButtonIdle,
		inputMapCard,
		true,
		true
	);

}

static String gSceneBrowserNewType{};
static String gSceneBrowserRenamingPath{};
static String gSceneBrowserDeleteConfirmPath{};
static String gSceneBrowserError{};

void Editor::OpenSceneBrowserModal()
{
	if (!ProjectManager::HasActiveProject()) { return; }

	gSceneBrowserRenamingPath.Clear();
	gSceneBrowserDeleteConfirmPath.Clear();
	gSceneBrowserError.Clear();

	Vector<String> types = SceneManager::GetRegisteredSceneTypes();
	if (gSceneBrowserNewType.Empty() || types.Find(gSceneBrowserNewType) == U64_MAX)
	{
		// Prefer a project-registered scene type if one exists (e.g. DefaultScene), otherwise Default
		gSceneBrowserNewType = "Default";
		for (const String& t : types)
		{
			if (t != "Default") { gSceneBrowserNewType = t; break; }
		}
	}

	savedSceneBrowserScrollY = 0.0f;
	EditorModalManager::Open(EditorModalId::SceneBrowser);
}

void Editor::BuildSceneBrowserModal()
{
	EditorUI::SaveScrollOffset(sceneBrowserScrollViewport, savedSceneBrowserScrollY);
	if (!ProjectManager::HasActiveProject()) { EditorModalManager::Close(); return; }

	const Vector<SceneAssetInfo> scenes = SceneManager::ListProjectScenes();
	const Vector<String> registeredTypes = SceneManager::GetRegisteredSceneTypes();

	EditorUI::ModalFrame mf = EditorUI::BeginModal(
		EditorModalManager::Backdrop(),
		String(FORMAT, "Scene Browser  (", scenes.Size(), ")"),
		560.0f, 760.0f, 400.0f, 640.0f, 20.0f, 20.0f, 64.0f
	);
	Entity sceneBrowserCard = mf.card;
	const F32 cardW = mf.cardW;
	const F32 cardH = mf.cardH;
	const F32 pad = mf.pad;
	const F32 innerW = mf.innerW;

	const String& startSceneRel = ProjectManager::Active().config.startScene;
	UI::CreateLabel(
		{ { pad, 42.0f }, { innerW - 96.0f, 18_px } },
		String(FORMAT, "Start Scene: ", startSceneRel.Empty() ? "(none)" : startSceneRel,
			"   |   Active: ", currentLevel.Empty() ? "(unsaved)" : currentLevel),
		12.0f, EditorTheme::TextMuted, sceneBrowserCard, false, false, true
	);

	UI::CreateButton(
		{ { cardW - pad - 76.0f, 16_px }, { 76_px, 28_px } },
		"Close",
		[]() {
		gSceneBrowserRenamingPath.Clear();
		gSceneBrowserDeleteConfirmPath.Clear();
		gSceneBrowserError.Clear();
		UI::ClearFocus();
		EditorModalManager::Close();
	},
		EditorTheme::ButtonIdle,
		sceneBrowserCard,
		true,
		true
	);

	// Create New Scene bar
	const F32 createBarY = 68.0f;
	Entity createBar = UI::CreatePanel({ { pad, createBarY }, { innerW, 44_px } }, EditorTheme::Surface, sceneBrowserCard);
	UI::SetBorder(createBar, 1.0f, EditorTheme::BorderSubtle, 5.0f);

	const F32 newBtnW = 94.0f;
	const F32 typeBtnW = 152.0f;
	const F32 nameInputW = Math::Max(120.0f, innerW - newBtnW - typeBtnW - 32.0f);

	auto ConfirmCreateScene = [](const String& name) {
		if (!EditorUI::IsValidFileName(name))
		{
			gSceneBrowserError = "Enter a valid scene name (letters, numbers, _, -).";
			EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
			return;
		}
		String existingPath = String(FORMAT, "assets://scenes/", name, ".scene");
		Path phys = FileIO::ResolvePath(existingPath);
		if (!phys.Empty() && FileSystem::IsFile(phys))
		{
			gSceneBrowserError = "A scene named '" + name + "' already exists.";
			EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
			return;
		}
		gSceneBrowserError.Clear();
		CreateAndOpenNewScene(name, gSceneBrowserNewType);
		UI::ClearFocus();
		EditorModalManager::Close();
	};

	Entity newNameInput = UI::CreateTextInput({ { 8_px, 6_px }, { nameInputW, 32_px } }, {}, ConfirmCreateScene, createBar, true);
	UI::SetTextInputText(newNameInput, "", "New scene name (e.g. dungeon)...");

	UI::CreateButton(
		{ { 16.0f + nameInputW, 6_px }, { typeBtnW, 32_px } },
		"Type: " + gSceneBrowserNewType,
		[]() {
		Vector<String> types = SceneManager::GetRegisteredSceneTypes();
		if (types.Empty()) { return; }
		U64 idx = types.Find(gSceneBrowserNewType);
		U64 next = (idx == U64_MAX) ? 0 : ((idx + 1) % types.Size());
		gSceneBrowserNewType = types[next];
		EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
	},
		EditorTheme::ButtonIdle,
		createBar,
		true,
		true
	);

	UI::CreateButton(
		{ { innerW - newBtnW - 8.0f, 6_px }, { newBtnW, 32_px } },
		"+ New",
		[newNameInput, ConfirmCreateScene]() {
			if (!Registry::IsAlive(newNameInput.Id())) { return; }
			ConfirmCreateScene(Registry::GetComponent<UITextInput>(newNameInput.Id()).text);
		},
		EditorTheme::PlayActive, createBar, true, true
	);

	// Optional error banner
	F32 listTop = createBarY + 52.0f;
	if (!gSceneBrowserError.Empty())
	{
		Entity errTxt = UI::CreateText(
			{ { pad, listTop }, { innerW, 18_px } },
			gSceneBrowserError, 13_px, false, true, { 0.96f, 0.42f, 0.42f, 1.0f }, sceneBrowserCard
		);
		errTxt.AddComponent<UIIgnoreHitTest>();
		listTop += 22.0f;
	}

	// Scene List Scroll Area
	const F32 footerH = 44.0f;
	const F32 listH = Math::Max(120.0f, cardH - listTop - footerH - 12.0f);
	Entity listBox = UI::CreatePanel({ { pad, listTop }, { innerW, listH } }, EditorTheme::Surface, sceneBrowserCard);
	UI::SetBorder(listBox, 1.0f, EditorTheme::BorderSubtle, 5.0f);

	ScrollAreaEntities scroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, listBox, true);
	sceneBrowserScrollViewport = scroll.viewport;

	const F32 rowPad = 8.0f;
	const F32 rowW = Math::Max(200.0f, innerW - 26.0f);
	F32 sy = 8.0f;

	if (scenes.Empty())
	{
		Entity empty = UI::CreateText(
			{ { 14_px, 14_px }, { rowW - 16.0f, 24_px } },
			"No scenes in this project yet. Create one above!", 14_px, false, true, EditorTheme::TextMuted, scroll.content
		);
		empty.AddComponent<UIIgnoreHitTest>();
	}
	else
	{
		for (U32 i = 0; i < static_cast<U32>(scenes.Size()); ++i)
		{
			const SceneAssetInfo& info = scenes[i];
			const bool isActive = (!currentScenePath.Empty() && currentScenePath == info.virtualPath) ||
				(currentScenePath.Empty() && !currentLevel.Empty() && currentLevel == info.stem);
			const bool isRenaming = (gSceneBrowserRenamingPath == info.virtualPath);
			const bool isConfirmDel = (gSceneBrowserDeleteConfirmPath == info.virtualPath);
			const F32 rowH = isRenaming ? 88.0f : 56.0f;

			Color rowBg = isActive ? Color{ 0.16f, 0.23f, 0.30f, 1.0f } : EditorTheme::SurfaceAlt;
			Entity row = UI::CreatePanel({ { rowPad, sy }, { rowW, rowH } }, rowBg, scroll.content);
			UI::SetBorder(row, 1.0f, isActive ? EditorTheme::ButtonActive : (info.isStartScene ? EditorTheme::SelectionGold : EditorTheme::BorderSubtle), 5.0f);

			// Title + Badges
			String displayTitle = info.name;
			if (isActive)           { displayTitle += "  [ACTIVE]"; }
			if (info.isStartScene)  { displayTitle += "  [START]"; }
			if (!info.hasSceneFile) { displayTitle += "  [LEGACY]"; }

			Entity nameTxt = UI::CreateText(
				{ { 10_px, 6_px }, { rowW - 292.0f, 22_px } },
				displayTitle, 14_px, false, true, isActive ? Color{ 0.72f, 0.90f, 1.0f, 1.0f } : EditorTheme::TextPrimary, row
			);
			nameTxt.AddComponent<UIIgnoreHitTest>();

			Entity metaTxt = UI::CreateText(
				{ { 10_px, 29_px }, { rowW - 292.0f, 18_px } },
				String(FORMAT, info.relativePath, "   |   Type: ", info.config.type),
				12_px, false, true, EditorTheme::TextMuted, row
			);
			metaTxt.AddComponent<UIIgnoreHitTest>();

			// Action buttons along right edge of row
			const String vpath = info.virtualPath;
			const String relPath = info.relativePath;
			const String stem = info.stem;
			const String curType = info.config.type;
			const bool hasFile = info.hasSceneFile;
			const bool isStart = info.isStartScene;

			F32 bx = rowW - 8.0f;

			// Delete (2-click confirm)
			const F32 delW = isConfirmDel ? 54_px.value : 36_px.value;
			bx -= delW;
			UI::CreateButton(
				{ { bx, 13_px }, { delW, 28_px } },
				isConfirmDel ? "Sure?" : "Del",
				[vpath, stem, isActive, isConfirmDel]() {
				if (!isConfirmDel)
				{
					gSceneBrowserDeleteConfirmPath = vpath;
					gSceneBrowserRenamingPath.Clear();
					EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
					return;
				}
				gSceneBrowserDeleteConfirmPath.Clear();
				if (SceneManager::DeleteScene(vpath, true))
				{
					if (isActive)
					{
						currentLevel.Clear();
						currentScenePath.Clear();
						currentSceneType = "Default";
						Tilemap::UnloadImmediate();
						Registry::ClearGameEntities();
						ClearUndoHistory();
						entityPaletteDirty = true;
						hierarchyWindowDirty = true;
						lightPaletteDirty = true;
					}
					SetStatusToast("Deleted scene '" + stem + "'.");
				}
				else
				{
					gSceneBrowserError = "Failed to delete scene '" + stem + "'.";
				}
				EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
				UpdateStatusText();
			},
				isConfirmDel ? Color{ 0.78f, 0.22f, 0.22f, 1.0f } : Color{ 0.34f, 0.18f, 0.20f, 1.0f },
				row,
				true,
				true
			);

			// Rename
			bx -= 44.0f;
			UI::CreateButton(
				{ { bx, 13_px }, { 40_px, 28_px } },
				"Ren",
				[vpath, isRenaming]() {
				gSceneBrowserDeleteConfirmPath.Clear();
				gSceneBrowserRenamingPath = isRenaming ? String{} : vpath;
				gSceneBrowserError.Clear();
				EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
			},
				isRenaming ? EditorTheme::ButtonActive : EditorTheme::ButtonIdle,
				row,
				true,
				true
			);

			// Duplicate
			bx -= 44.0f;
			UI::CreateButton(
				{ { bx, 13_px }, { 40_px, 28_px } },
				"Dup",
				[vpath, stem, isActive]() {
				if (isActive && !currentLevel.Empty())
				{
					SaveLevel(currentLevel);
				}
				String candidate = stem + "_Copy";
				U32 suffix = 2;
				while (FileSystem::IsFile(FileIO::ResolvePath(String(FORMAT, "assets://scenes/", candidate, ".scene"))))
				{
					candidate = String(FORMAT, stem, "_Copy", suffix++);
				}
				if (SceneManager::DuplicateScene(vpath, candidate))
				{
					SetStatusToast("Duplicated scene -> '" + candidate + "'.");
					gSceneBrowserError.Clear();
				}
				else
				{
					gSceneBrowserError = "Failed to duplicate scene '" + stem + "'.";
				}
				EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
			},
				EditorTheme::ButtonIdle,
				row,
				true,
				true
			);

			// Cycle Scene Type
			bx -= 48.0f;
			UI::CreateButton(
				{ { bx, 13_px }, { 44_px, 28_px } },
				"Type",
				[vpath, stem, curType, hasFile, isActive]() {
				Vector<String> types = SceneManager::GetRegisteredSceneTypes();
				if (types.Empty()) { return; }
				U64 idx = types.Find(curType);
				U64 next = (idx == U64_MAX) ? 0 : ((idx + 1) % types.Size());
				const String& nextType = types[next];

				SceneConfig cfg{};
				if (!hasFile || !SceneManager::ReadSceneConfig(vpath, cfg))
				{
					cfg.name = stem;
					cfg.tilemapPath = String(FORMAT, "assets://tilemaps/", stem, ".tilemap");
					cfg.entitiesPath = String(FORMAT, "assets://scenes/", stem, ".entities");
				}
				cfg.type = nextType;
				if (SceneManager::WriteSceneFile(vpath, cfg))
				{
					if (isActive) { currentSceneType = nextType; }
					SetStatusToast(String(FORMAT, "Scene '", stem, "' type -> ", nextType));
				}
				EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
			},
				EditorTheme::ButtonIdle,
				row,
				true,
				true
			);

			// Set Start Scene
			bx -= 52.0f;
			UI::CreateButton(
				{ { bx, 13_px }, { 48_px, 28_px } },
				"Start",
				[vpath, relPath, stem, hasFile]() {
				if (!hasFile)
				{
					SceneConfig cfg{};
					cfg.name = stem;
					cfg.type = gSceneBrowserNewType.Empty() ? String("Default") : gSceneBrowserNewType;
					cfg.tilemapPath = String(FORMAT, "assets://tilemaps/", stem, ".tilemap");
					cfg.entitiesPath = String(FORMAT, "assets://scenes/", stem, ".entities");
					SceneManager::WriteSceneFile(vpath, cfg);
				}
				if (SceneManager::SetStartScene(relPath))
				{
					SetStatusToast("Start Scene set to '" + relPath + "'.");
				}
				EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
			},
				isStart ? Color{ 0.56f, 0.44f, 0.14f, 1.0f } : EditorTheme::ButtonIdle,
				row,
				true,
				true
			);

			// Open Scene
			bx -= 54.0f;
			UI::CreateButton(
				{ { bx, 13_px }, { 50_px, 28_px } },
				"Open",
				[vpath, stem, hasFile]() {
				if (hasFile)
				{
					OpenScene(vpath);
				}
				else
				{
					LoadLevel(stem);
					SaveLevel(stem); // Upgrade legacy level to a proper .scene file
				}
				UI::ClearFocus();
				EditorModalManager::Close();
				UpdateStatusText();
			},
				isActive ? EditorTheme::PlayActive : EditorTheme::ButtonActive,
				row,
				true,
				true
			);

			// Inline rename bar
			if (isRenaming)
			{
				auto ApplyRenameScene = [vpath, isActive](const String& newName) {
					if (!EditorUI::IsValidFileName(newName))
					{
						gSceneBrowserError = "Invalid scene name.";
						EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
						return;
					}
					if (isActive && !currentLevel.Empty())
					{
						SaveLevel(currentLevel);
					}
					String newVPath;
					if (SceneManager::RenameScene(vpath, newName, &newVPath))
					{
						if (isActive)
						{
							currentLevel = newName;
							currentScenePath = newVPath;
						}
						gSceneBrowserRenamingPath.Clear();
						gSceneBrowserError.Clear();
						SetStatusToast("Renamed scene -> '" + newName + "'.");
						UpdateStatusText();
					}
					else
					{
						gSceneBrowserError = "Rename failed (target name may already exist).";
					}
					EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
				};

				Entity renInput = UI::CreateTextInput({ { 10_px, 52_px }, { rowW - 156.0f, 28_px } }, {}, ApplyRenameScene, row, true);
				UI::SetTextInputText(renInput, stem, "New scene name...");

				UI::CreateButton({ { rowW - 140.0f, 52_px }, { 64_px, 28_px } }, "Apply", [renInput, ApplyRenameScene]() {
					if (!Registry::IsAlive(renInput.Id())) { return; }
					ApplyRenameScene(Registry::GetComponent<UITextInput>(renInput.Id()).text);
				}, EditorTheme::PlayActive, row, true, true);

				UI::CreateButton(
					{ { rowW - 70.0f, 52_px }, { 62_px, 28_px } },
					"Cancel",
					[]() {
					gSceneBrowserRenamingPath.Clear();
					gSceneBrowserError.Clear();
					EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
				},
					EditorTheme::ButtonIdle,
					row,
					true,
					true
				);
			}

			sy += rowH + 6.0f;
		}
	}

	UI::CreateContainer({ { rowPad, sy }, { rowW, 8_px } }, scroll.content).AddComponent<UIIgnoreHitTest>();

	EditorUI::RestoreScrollOffset(scroll.viewport, savedSceneBrowserScrollY);

	// Footer: Default Transition Style + Preview + Save Current
	const F32 footY = cardH - footerH + 6.0f;
	const SceneTransitionConfig& defTr = SceneManager::GetDefaultTransition();

	UI::CreateButton(
		{ { pad, footY }, { 196_px, 30_px } },
		String(FORMAT, "Transition: ", SceneManager::TransitionTypeName(defTr.type)),
		[]() {
		SceneTransitionConfig cfg = SceneManager::GetDefaultTransition();
		U8 next = static_cast<U8>(cfg.type) + 1u;
		if (next >= static_cast<U8>(TransitionType::Count)) { next = 1u; } // Cycle Fade..Pixelate
		cfg.type = static_cast<TransitionType>(next);
		SceneManager::SetDefaultTransition(cfg);
		EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
	},
		EditorTheme::ButtonIdle,
		sceneBrowserCard,
		true,
		true
	);

	UI::CreateButton(
		{ { pad + 204.0f, footY }, { 114_px, 30_px } },
		"Test Effect",
		[]() {
		UI::ClearFocus();
		EditorModalManager::Close();
		isPreviewViewport = true;
		UI::SetActiveTab(viewportTabBar.root, 1, false);
		SyncViewportMode();
		SceneTransitionConfig cfg = SceneManager::GetDefaultTransition();
		if (cfg.type == TransitionType::None) { cfg.type = TransitionType::Fade; }
		SceneManager::PlayOverlayTransition(cfg);
		SetStatusToast(String(FORMAT, "Previewing ", SceneManager::TransitionTypeName(cfg.type), " transition..."), false, 2.5);
	},
		{ 0.20f, 0.42f, 0.56f, 1.0f },
		sceneBrowserCard,
		true,
		true
	);

	UI::CreateButton(
		{ { cardW - pad - 110.0f, footY }, { 110_px, 30_px } },
		"Save Current",
		[]() {
		if (!currentLevel.Empty())
		{
			SaveLevel(currentLevel);
			SetStatusToast("Saved scene '" + currentLevel + "'.");
			EditorModalManager::MarkDirty(EditorModalId::SceneBrowser);
		}
		else
		{
			EditorModalManager::Open(EditorModalId::SaveScene);
		}
	},
		EditorTheme::ButtonIdle,
		sceneBrowserCard,
		true,
		true
	);

}

