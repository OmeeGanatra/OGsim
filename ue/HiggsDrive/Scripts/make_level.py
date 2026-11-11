import unreal
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
lvl = '/Game/Higgs/Maps/L_Mumbai'
if unreal.EditorAssetLibrary.does_asset_exist(lvl): unreal.EditorAssetLibrary.delete_asset(lvl)
les.new_level(lvl)
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
w.get_world_settings().set_editor_property('default_game_mode', unreal.load_class(None, '/Script/HiggsNH.HiggsGameMode'))
unreal.log(f'LEVEL saved={les.save_current_level()}')
