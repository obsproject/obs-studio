/******************************************************************************
    Copyright (C) 2023 by Lain Bailey <lain@obsproject.com>
                          Zachary Lund <admin@computerquip.com>
                          Philippe Groarke <philippe.groarke@gmail.com>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/

#include "OBSBasic.hpp"

#include <components/VolumeControl.hpp>
#include <dialogs/OBSBasicFilters.hpp>
#include <dialogs/OBSBasicSourceSelect.hpp>

extern void undo_redo(const std::string &data);

void OBSBasic::on_actionCopyTransform_triggered()
{
	OBSSceneItem item = GetCurrentSceneItem();

	obs_sceneitem_get_info2(item, &copiedTransformInfo);
	obs_sceneitem_get_crop(item, &copiedCropInfo);

	ui->actionPasteTransform->setEnabled(true);
	hasCopiedTransform = true;
}

void OBSBasic::on_actionPasteTransform_triggered()
{
	OBSDataAutoRelease wrapper = obs_scene_save_transform_states(GetCurrentScene(), false);
	auto func = [](obs_scene_t *, obs_sceneitem_t *item, void *) {
		if (!obs_sceneitem_selected(item)) {
			return true;
		}
		if (obs_sceneitem_locked(item)) {
			return true;
		}

		OBSBasic *main = OBSBasic::Get();

		obs_sceneitem_defer_update_begin(item);
		obs_sceneitem_set_info2(item, &main->copiedTransformInfo);
		obs_sceneitem_set_crop(item, &main->copiedCropInfo);
		obs_sceneitem_defer_update_end(item);

		return true;
	};

	obs_scene_enum_items(GetCurrentScene(), func, nullptr);

	OBSDataAutoRelease rwrapper = obs_scene_save_transform_states(GetCurrentScene(), false);

	std::string undo_data(obs_data_get_json(wrapper));
	std::string redo_data(obs_data_get_json(rwrapper));
	undo_s.add_action(QTStr("Undo.Transform.Paste").arg(obs_source_get_name(GetCurrentSceneSource())), undo_redo,
			  undo_redo, undo_data, redo_data);
}

void OBSBasic::on_actionCopySource_triggered()
{
	clipboard.clear();

	for (auto &selectedSource : GetAllSelectedSourceItems()) {
		copySceneItem(ui->sources->Get(selectedSource.row()));
	}
	UpdateEditMenu();
}

void OBSBasic::copySceneItem(OBSSceneItem item)
{
	if (!item) {
		return;
	}

	OBSSource source = obs_sceneitem_get_source(item);

	SourceCopyInfo copyInfo;
	copyInfo.weak_source = OBSGetWeakRef(source);
	obs_sceneitem_get_info2(item, &copyInfo.transform);
	obs_sceneitem_get_crop(item, &copyInfo.crop);
	copyInfo.blend_method = obs_sceneitem_get_blending_method(item);
	copyInfo.blend_mode = obs_sceneitem_get_blending_mode(item);
	copyInfo.visible = obs_sceneitem_visible(item);
	copyInfo.scale_type = obs_sceneitem_get_scale_filter(item);
	copyInfo.show_transition_id = obs_source_get_id(obs_sceneitem_get_transition(item, true));
	copyInfo.hide_transition_id = obs_source_get_id(obs_sceneitem_get_transition(item, false));

	OBSDataAutoRelease newShowData = obs_data_create();
	OBSDataAutoRelease oldShowData = obs_source_get_settings(obs_sceneitem_get_transition(item, true));
	obs_data_apply(newShowData, oldShowData);
	copyInfo.show_transition_settings = newShowData.Get();

	OBSDataAutoRelease newHideData = obs_data_create();
	OBSDataAutoRelease oldHideData = obs_source_get_settings(obs_sceneitem_get_transition(item, false));
	obs_data_apply(newHideData, oldHideData);
	copyInfo.hide_transition_settings = newHideData.Get();

	copyInfo.show_transition_duration = obs_sceneitem_get_transition_duration(item, true);
	copyInfo.hide_transition_duration = obs_sceneitem_get_transition_duration(item, false);

	OBSDataAutoRelease newPrivData = obs_data_create();
	OBSDataAutoRelease oldPrivData = obs_sceneitem_get_private_settings(item);
	obs_data_apply(newPrivData, oldPrivData);
	copyInfo.private_settings = newPrivData.Get();

	clipboard.push_back(copyInfo);
}

void OBSBasic::on_actionPasteRef_triggered()
{
	pasteSceneItem(GetCurrentScene(), false);
}

void OBSBasic::pasteSceneItem(OBSScene scene, bool duplicate)
{
	if (!scene || !clipboard.size()) {
		return;
	}

	OBSSource scene_source = obs_scene_get_source(scene);
	OBSData undo_data = BackupScene(scene_source);

	undo_s.push_disabled();

	for (size_t i = clipboard.size(); i > 0; i--) {
		SourceCopyInfo &copyInfo = clipboard[i - 1];

		OBSSource source = OBSGetStrongRef(copyInfo.weak_source);
		if (!source) {
			continue;
		}

		const char *name = obs_source_get_name(source);

		/* do not allow duplicate refs of the same group in the same
		 * scene */
		if (!duplicate && !!obs_scene_get_group(scene, name)) {
			continue;
		}

		OBSBasicSourceSelect::sourcePaste(copyInfo, duplicate, scene);
		RefreshSources(scene);
	}

	undo_s.pop_disabled();

	QString action_name = QTStr(duplicate ? "Undo.PasteSource" : "Undo.PasteSourceRef");
	const char *scene_name = obs_source_get_name(scene_source);

	OBSData redo_data = BackupScene(scene_source);
	CreateSceneUndoRedoAction(action_name.arg(scene_name), undo_data, redo_data);
}

void OBSBasic::on_actionPasteDup_triggered()
{
	pasteSceneItem(GetCurrentScene(), true);
}

void OBSBasic::SourcePasteFilters(OBSSource source, OBSSource dstSource)
{
	if (source == dstSource) {
		return;
	}

	OBSDataArrayAutoRelease undo_array = obs_source_backup_filters(dstSource);
	obs_source_copy_filters(dstSource, source);
	OBSDataArrayAutoRelease redo_array = obs_source_backup_filters(dstSource);

	const char *srcName = obs_source_get_name(source);
	const char *dstName = obs_source_get_name(dstSource);
	QString text = QTStr("Undo.Filters.Paste.Multiple").arg(srcName, dstName);

	CreateFilterPasteUndoRedoAction(text, dstSource, undo_array, redo_array);
}

void OBSBasic::actionCopyFilters()
{
	// FIXME: https://github.com/obsproject/obs-studio/issues/13444
	// sender() is a brittle and outdated way to work with signals/slots.
	QAction *action = static_cast<QAction *>(sender());
	obs_source_t *source = action->property("source").value<OBSSource>();

	if (!source) {
		return;
	}

	copyFiltersSource_ = obs_source_get_weak_source(source);
	ui->actionPasteFilters->setEnabled(true);
}

void OBSBasic::actionPasteFilters()
{
	// FIXME: https://github.com/obsproject/obs-studio/issues/13444
	// sender() is a brittle and outdated way to work with signals/slots.
	QAction *action = static_cast<QAction *>(sender());
	obs_source_t *dstSource = action->property("source").value<OBSSource>();

	if (!dstSource) {
		return;
	}

	OBSSourceAutoRelease source = obs_weak_source_get_source(copyFiltersSource());

	SourcePasteFilters(source.Get(), dstSource);
}

void OBSBasic::copyFiltersFromSource(const OBSSource &source)
{
	if (!source) {
		return;
	}

	copyFiltersSource_ = obs_source_get_weak_source(source);
	ui->actionPasteFilters->setEnabled(true);
}

void OBSBasic::pasteFiltersToSource(const OBSSource &targetSource)
{
	if (!targetSource) {
		return;
	}

	OBSSourceAutoRelease source = obs_weak_source_get_source(copyFiltersSource());
	SourcePasteFilters(source.Get(), targetSource.Get());
}

void OBSBasic::SceneCopyFilters()
{
	OBSSource source = GetCurrentSceneSource();
	copyFiltersFromSource(source);
}

void OBSBasic::ScenePasteFilters()
{
	OBSSource source = GetCurrentSceneSource();
	pasteFiltersToSource(source);
}

void OBSBasic::on_actionCopyFilters_triggered()
{
	OBSSceneItem item = GetCurrentSceneItem();

	if (!item) {
		return;
	}

	OBSSource source = obs_sceneitem_get_source(item);

	copyFiltersSource_ = obs_source_get_weak_source(source);

	ui->actionPasteFilters->setEnabled(true);
}

void OBSBasic::CreateFilterPasteUndoRedoAction(const QString &text, obs_source_t *source, obs_data_array_t *undo_array,
					       obs_data_array_t *redo_array)
{
	auto undo_redo = [this](const std::string &json) {
		OBSDataAutoRelease data = obs_data_create_from_json(json.c_str());
		OBSDataArrayAutoRelease array = obs_data_get_array(data, "array");
		OBSSourceAutoRelease source = obs_get_source_by_uuid(obs_data_get_string(data, "uuid"));

		obs_source_restore_filters(source, array);

		if (filters) {
			filters->UpdateSource(source);
		}
	};

	const char *uuid = obs_source_get_uuid(source);

	OBSDataAutoRelease undo_data = obs_data_create();
	OBSDataAutoRelease redo_data = obs_data_create();
	obs_data_set_array(undo_data, "array", undo_array);
	obs_data_set_array(redo_data, "array", redo_array);
	obs_data_set_string(undo_data, "uuid", uuid);
	obs_data_set_string(redo_data, "uuid", uuid);

	undo_s.add_action(text, undo_redo, undo_redo, obs_data_get_json(undo_data), obs_data_get_json(redo_data));
}

void OBSBasic::on_actionPasteFilters_triggered()
{
	OBSSourceAutoRelease source = obs_weak_source_get_source(copyFiltersSource());

	OBSSceneItem sceneItem = GetCurrentSceneItem();
	OBSSource dstSource = obs_sceneitem_get_source(sceneItem);

	SourcePasteFilters(source.Get(), dstSource);
}

OBS::ItemPasteType OBSBasic::getItemPasteType()
{
	if (clipboard.empty()) {
		return OBS::ItemPasteType::Invalid;
	}

	bool allowPastingReference = true;
	bool allowPastingDuplicate = true;
	for (size_t i = clipboard.size(); i > 0; i--) {
		const size_t idx = i - 1;
		OBSWeakSource &weak = clipboard[idx].weak_source;
		if (obs_weak_source_expired(weak)) {
			clipboard.erase(clipboard.begin() + idx);
			continue;
		}
		OBSSourceAutoRelease strong = obs_weak_source_get_source(weak.Get());
		if (allowPastingDuplicate && obs_source_get_output_flags(strong) & OBS_SOURCE_DO_NOT_DUPLICATE) {
			allowPastingDuplicate = false;
		}

		if (allowPastingReference && obs_source_is_group(strong)) {
			allowPastingReference = false;
		}
	}

	if (allowPastingReference && allowPastingDuplicate) {
		return OBS::ItemPasteType::Both;
	} else if (allowPastingReference) {
		return OBS::ItemPasteType::Reference;
	} else if (allowPastingDuplicate) {
		return OBS::ItemPasteType::Duplicate;
	}

	return OBS::ItemPasteType::Invalid;
}
