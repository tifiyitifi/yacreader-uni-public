<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="zh_CN">
<context>
    <name>DBHelper</name>
    <message>
        <location filename="../YACReaderLibrary/db_helper.cpp" line="2148"/>
        <source>The folder entry could not be found in the library database.</source>
        <translation>在库数据库中找不到该文件夹的记录。</translation>
    </message>
</context>
<context>
    <name>FileComic</name>
    <message>
        <location filename="../common/comic.cpp" line="531"/>
        <source>CRC error on page (%1): some of the pages will not be displayed correctly</source>
        <translation>第 %1 页 CRC 校验失败: 部分页面将无法正确显示</translation>
    </message>
    <message>
        <location filename="../common/comic.cpp" line="538"/>
        <source>Unknown error opening the file</source>
        <translation>打开文件时出现未知错误</translation>
    </message>
    <message>
        <location filename="../common/comic.cpp" line="645"/>
        <source>7z not found</source>
        <translation>未找到 7z</translation>
    </message>
    <message>
        <location filename="../common/comic.cpp" line="651"/>
        <location filename="../common/comic.cpp" line="672"/>
        <source>Format not supported</source>
        <translation>不支持的文件格式</translation>
    </message>
</context>
<context>
    <name>LibraryCreator</name>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="274"/>
        <source>Unable to create the library data folder: %1. Check folder access and available disk space.</source>
        <translation>无法创建书库数据文件夹：%1。请检查文件夹访问权限和可用磁盘空间。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="279"/>
        <source>The library data folder is missing: %1. Restore it or recreate the library before updating.</source>
        <translation>书库数据文件夹缺失：%1。请先恢复该文件夹或重新创建书库，再进行更新。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="327"/>
        <source>The library database is missing: %1. Restore a backup or recreate the library before updating.</source>
        <translation>书库数据库缺失：%1。请先恢复备份或重新创建书库，再进行更新。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="341"/>
        <source>The library folder is empty: %1. Nothing was changed. Restore the library files (an external drive or network location may be disconnected) and try again.</source>
        <translation>资料库文件夹是空的：%1。未做任何更改。请恢复资料库文件（外接硬盘或网络位置可能未连接），然后重试。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="376"/>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="438"/>
        <source>Unable to start a library database transaction: %1</source>
        <translation>无法启动书库数据库事务：%1</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="394"/>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="484"/>
        <source>Unable to commit the library database: %1</source>
        <translation>无法提交书库数据库事务：%1</translation>
    </message>
</context>
<context>
    <name>LibraryMaintenanceLock</name>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="489"/>
        <source>The library lock owner changed. Retry the operation and review the new owner before recovering it.</source>
        <translation>书库锁的所有者已更改。请重试操作并检查新的所有者，然后再恢复访问。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="493"/>
        <source>Unable to remove the maintenance lock: %1. Make sure the file is not read-only and that you can write to the library data folder, then retry.</source>
        <translation>无法移除维护锁：%1。请确保文件不是只读的，且您可以写入书库数据文件夹，然后重试。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="567"/>
        <source>A folder is occupying the maintenance lock file path: %1. Rename or move that folder before retrying.</source>
        <translation>维护锁文件路径被文件夹占用：%1。请先重命名或移动该文件夹，然后重试。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="569"/>
        <source>Unable to create the library lock file: %1. Check write permissions for the library data folder.</source>
        <translation>无法创建书库锁文件：%1。请检查书库数据文件夹的写入权限。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="571"/>
        <source>The library data folder is missing: %1. Restore the folder or recreate the library before updating it.</source>
        <translation>书库数据文件夹缺失：%1。请恢复该文件夹或重新创建书库，然后再更新。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="574"/>
        <source>Unable to create the library lock file: %1. Check available disk space and access to the library data folder.</source>
        <translation>无法创建书库锁文件：%1。请检查可用磁盘空间和书库数据文件夹的访问权限。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="577"/>
        <source>The library has a maintenance lock whose owner could not be verified (%1)%2</source>
        <translation>书库存在维护锁，但无法验证其所有者（%1）%2</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="578"/>
        <source>Another maintenance operation is using this library (%1)%2</source>
        <translation>另一个维护操作正在使用此书库（%1）%2</translation>
    </message>
</context>
<context>
    <name>QCoreApplication</name>
    <message>
        <location filename="main.cpp" line="88"/>
        <source>
YACReaderLibraryServer is the headless (no GUI) version of YACReaderLibrary.

This application supports persistent settings. To set them up, edit this file: %1
To learn about the available settings, please check the documentation at https://raw.githubusercontent.com/YACReader/yacreader/develop/YACReaderLibraryServer/SETTINGS_README.md</source>
        <translation>
YACReaderLibraryServer 是 YACReaderLibrary 的无界面（无 GUI）版本。

此应用支持持久化设置。要进行设置，请编辑此文件：%1
要了解可用设置，请查看文档：https://raw.githubusercontent.com/YACReader/yacreader/develop/YACReaderLibraryServer/SETTINGS_README.md</translation>
    </message>
</context>
<context>
    <name>SearchFieldRegistry</name>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="16"/>
        <source>Text, quoted text</source>
        <translation>文本、带引号的文本</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="18"/>
        <source>Integer</source>
        <translation>整数</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="21"/>
        <source>Boolean (true / false)</source>
        <translation>布尔值 (true / false)</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="24"/>
        <source>Integer (number of days)</source>
        <translation>整数（天数）</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="27"/>
        <source>Enum (comic, manga, westernmanga, webcomic/web, 4koma/yonkoma)</source>
        <translation>枚举 (comic, manga, westernmanga, webcomic/web, 4koma/yonkoma)</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="100"/>
        <source>Comic title</source>
        <translation>漫画标题</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="101"/>
        <source>Series name</source>
        <translation>系列名称</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="102"/>
        <source>Issue number</source>
        <translation>期号</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="103"/>
        <source>Volume identifier</source>
        <translation>卷标识</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="104"/>
        <source>Reading format</source>
        <translation>阅读格式</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="105"/>
        <source>Comic rating</source>
        <translation>漫画评分</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="106"/>
        <source>Textual tags</source>
        <translation>文本标签</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="108"/>
        <source>Writer credit</source>
        <translation>编剧署名</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="109"/>
        <source>Penciller credit</source>
        <translation>线稿师署名</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="110"/>
        <source>Inker credit</source>
        <translation>墨线师署名</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="111"/>
        <source>Colorist credit</source>
        <translation>上色师署名</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="112"/>
        <source>Letterer credit</source>
        <translation>嵌字师署名</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="113"/>
        <source>Cover artist credit</source>
        <translation>封面画师署名</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="114"/>
        <source>Editor credit</source>
        <translation>编辑署名</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="116"/>
        <source>Story arc name</source>
        <translation>故事线名称</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="117"/>
        <source>Position within a story arc</source>
        <translation>故事线中的位置</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="118"/>
        <source>Number of issues in a story arc</source>
        <translation>故事线中的期数</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="119"/>
        <source>Characters appearing in the comic</source>
        <translation>漫画中出现的角色</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="120"/>
        <source>Teams appearing in the comic</source>
        <translation>漫画中出现的团队</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="121"/>
        <source>Locations appearing in the comic</source>
        <translation>漫画中出现的地点</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="122"/>
        <source>Primary character or team</source>
        <translation>主要角色或团队</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="123"/>
        <source>Comic synopsis</source>
        <translation>漫画简介</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="125"/>
        <source>Publisher name</source>
        <translation>出版社名称</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="126"/>
        <source>Publishing imprint</source>
        <translation>出版品牌</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="127"/>
        <source>Publication format</source>
        <translation>出版格式</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="128"/>
        <source>Recommended age rating</source>
        <translation>建议年龄分级</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="129"/>
        <source>Comic genre</source>
        <translation>漫画题材</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="130"/>
        <source>ISO language code</source>
        <translation>ISO 语言代码</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="131"/>
        <source>Publication date metadata</source>
        <translation>出版日期元数据</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="132"/>
        <source>Series grouping metadata</source>
        <translation>系列分组元数据</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="133"/>
        <source>Alternate series name</source>
        <translation>备用系列名称</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="134"/>
        <source>Alternate issue number</source>
        <translation>备用期号</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="135"/>
        <source>Alternate series issue count</source>
        <translation>备用系列期数</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="136"/>
        <source>Number of issues in the series</source>
        <translation>系列期数</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="138"/>
        <source>Whether the comic is marked as read</source>
        <translation>漫画是否标记为已读</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="139"/>
        <source>Whether reading has started</source>
        <translation>是否已开始阅读</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="140"/>
        <source>Whether metadata has been edited</source>
        <translation>元数据是否已编辑</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="141"/>
        <source>Whether the comic is in color</source>
        <translation>漫画是否为彩色</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="142"/>
        <source>Number of pages</source>
        <translation>页数</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="143"/>
        <source>Comic file name</source>
        <translation>漫画文件名</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="144"/>
        <source>When the item was added</source>
        <translation>项目的添加时间</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="145"/>
        <source>When the comic was last opened</source>
        <translation>漫画上次打开时间</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="146"/>
        <source>Comic notes</source>
        <translation>漫画备注</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="147"/>
        <source>Review text</source>
        <translation>评论文本</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="149"/>
        <source>Parent folder name</source>
        <translation>上级文件夹名称</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="150"/>
        <source>Default reading format for the folder</source>
        <translation>文件夹的默认阅读格式</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="151"/>
        <source>Whether the folder is complete</source>
        <translation>文件夹是否完整</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="152"/>
        <source>Whether the folder is marked as finished</source>
        <translation>文件夹是否标记为已完结</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="153"/>
        <source>When the folder was updated</source>
        <translation>文件夹的更新时间</translation>
    </message>
</context>
<context>
    <name>YACReader</name>
    <message>
        <location filename="../YACReaderLibrary/yacreader_local_server.cpp" line="678"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="328"/>
        <source>A comic can only be deleted permanently from the Trash.</source>
        <translation>只有回收站中的漫画才能被彻底删除。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="185"/>
        <source>The destination folder could not be created.</source>
        <translation>无法创建目标文件夹。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="188"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="346"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="582"/>
        <source>The comic file could not be moved. Close any program using it and try again.</source>
        <translation>无法移动漫画文件。请关闭正在使用它的程序后重试。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="271"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="274"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="280"/>
        <source>The comic could not be removed from the trash.</source>
        <translation>无法把漫画从回收站中移除。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="377"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="439"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="452"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="510"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="523"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="625"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="638"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="667"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="704"/>
        <source>The library is not configured.</source>
        <translation>资料库未配置。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="313"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="397"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="482"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="553"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="673"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="714"/>
        <source>The library database could not be opened.</source>
        <translation>无法打开资料库数据库。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="318"/>
        <source>The comic is not part of this library any more.</source>
        <translation>这本漫画已不在该资料库中。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="322"/>
        <source>The comic is not inside the library.</source>
        <translation>这本漫画不在书库内。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="332"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="492"/>
        <source>The comic file could not be moved to the recycle bin. Close any program using it and try again.</source>
        <translation>无法将漫画文件移到回收站。请关闭正在使用它的程序后重试。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="336"/>
        <source>The comic could not be removed from the library.</source>
        <translation>无法从书库中移除这本漫画。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="340"/>
        <source>The file was deleted, but the library could not forget the comic.</source>
        <translation>文件已删除，但资料库无法移除这本漫画。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="350"/>
        <source>deleted</source>
        <translation>已删除</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="362"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="368"/>
        <source>The comic could not be moved to the trash. The file was put back.</source>
        <translation>无法把漫画移到回收站。文件已放回原处。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="436"/>
        <source>The comic is already in the trash. Delete it permanently with Shift+Delete.</source>
        <translation>这本漫画已经在回收站里。请用 Shift+Delete 永久删除。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="497"/>
        <source>The file was moved to the recycle bin, but the library could not forget the comic.</source>
        <translation>文件已移入回收站，但书库无法忘记这本漫画。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="561"/>
        <source>The metadata of this comic is not in the library any more.</source>
        <translation>这本漫画的元数据已不在资料库中。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="578"/>
        <source>The file of this comic is not in the trash any more.</source>
        <translation>这本漫画的文件已不在回收站里。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="583"/>
        <source>restored</source>
        <translation>已还原</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="587"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="613"/>
        <source>The comic could not be restored. The file was left in the trash.</source>
        <translation>无法还原这本漫画。文件仍留在回收站里。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="681"/>
        <source>The trash could not be read.</source>
        <translation>无法读取回收站。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="728"/>
        <source>The comics of this folder could not be read.</source>
        <translation>无法读取此文件夹中的漫画。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="745"/>
        <source>Some comics of this folder could not be deleted.</source>
        <translation>此文件夹中的部分漫画无法删除。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="401"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="405"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="486"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="490"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="557"/>
        <source>The comic is not in the trash any more.</source>
        <translation>这本漫画已不在回收站里。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="413"/>
        <source>deleting</source>
        <translation>正在删除</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="415"/>
        <source>The comic file could not be deleted. Close any program using it and try again.</source>
        <translation>无法删除漫画文件。请关闭正在使用它的程序后重试。</translation>
    </message>
</context>
<context>
    <name>YACReader::XMLInfoLibraryScanner</name>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="64"/>
        <source>The library database is missing. Restore a backup or recreate the library before rescanning XML information.</source>
        <translation>书库数据库缺失。请先恢复备份或重新创建书库，再重新扫描 XML 信息。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="76"/>
        <source>Unable to load the archive backend: %1</source>
        <translation>无法加载压缩包后端：%1</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="91"/>
        <source>Unable to start an XML rescan transaction.</source>
        <translation>无法启动 XML 重新扫描事务。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="107"/>
        <source>The selected folder is no longer in this library. Reload the library before rescanning.</source>
        <translation>选中的文件夹已不在此书库中。请重新加载书库后再扫描。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="109"/>
        <source>Unable to read comics for the XML rescan.</source>
        <translation>无法读取用于 XML 重新扫描的漫画。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="113"/>
        <source>Unable to commit XML metadata changes.</source>
        <translation>无法提交 XML 元数据更改。</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="157"/>
        <source>Unable to update XML metadata for %1.</source>
        <translation>无法更新 %1 的 XML 元数据。</translation>
    </message>
</context>
<context>
    <name>YACReaderLibrary</name>
    <message>
        <location filename="../YACReaderLibrary/yacreader_local_server.cpp" line="494"/>
        <source>YACReader Library is running without a window, so it cannot show comics.</source>
        <translation>YACReader 资料库正在无窗口运行，无法显示漫画。</translation>
    </message>
</context>
</TS>
