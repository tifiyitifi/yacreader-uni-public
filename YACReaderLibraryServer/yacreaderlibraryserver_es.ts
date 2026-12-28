<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="es_ES">
<context>
    <name>DBHelper</name>
    <message>
        <location filename="../YACReaderLibrary/db_helper.cpp" line="2148"/>
        <source>The folder entry could not be found in the library database.</source>
        <translation>No se ha encontrado la entrada de la carpeta en la base de datos de la biblioteca.</translation>
    </message>
</context>
<context>
    <name>FileComic</name>
    <message>
        <location filename="../common/comic.cpp" line="531"/>
        <source>CRC error on page (%1): some of the pages will not be displayed correctly</source>
        <translation>Error CRC en la página (%1): algunas de las páginas no se mostrarán correctamente</translation>
    </message>
    <message>
        <location filename="../common/comic.cpp" line="538"/>
        <source>Unknown error opening the file</source>
        <translation>Error desconocido al abrir el archivo</translation>
    </message>
    <message>
        <location filename="../common/comic.cpp" line="645"/>
        <source>7z not found</source>
        <translation>7z no encontrado</translation>
    </message>
    <message>
        <location filename="../common/comic.cpp" line="651"/>
        <location filename="../common/comic.cpp" line="672"/>
        <source>Format not supported</source>
        <translation>Formato no soportado</translation>
    </message>
</context>
<context>
    <name>LibraryCreator</name>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="274"/>
        <source>Unable to create the library data folder: %1. Check folder access and available disk space.</source>
        <translation>No se pudo crear la carpeta de datos de la biblioteca: %1. Comprueba el acceso a la carpeta y el espacio disponible.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="279"/>
        <source>The library data folder is missing: %1. Restore it or recreate the library before updating.</source>
        <translation>Falta la carpeta de datos de la biblioteca: %1. Restáurala o vuelve a crear la biblioteca antes de actualizar.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="327"/>
        <source>The library database is missing: %1. Restore a backup or recreate the library before updating.</source>
        <translation>Falta la base de datos de la biblioteca: %1. Restaura una copia de seguridad o vuelve a crear la biblioteca antes de actualizar.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="341"/>
        <source>The library folder is empty: %1. Nothing was changed. Restore the library files (an external drive or network location may be disconnected) and try again.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="376"/>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="438"/>
        <source>Unable to start a library database transaction: %1</source>
        <translation>No se pudo iniciar una transacción en la base de datos de la biblioteca: %1</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="394"/>
        <location filename="../YACReaderLibrary/library_creator.cpp" line="484"/>
        <source>Unable to commit the library database: %1</source>
        <translation>No se pudo confirmar la transacción en la base de datos de la biblioteca: %1</translation>
    </message>
</context>
<context>
    <name>LibraryMaintenanceLock</name>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="489"/>
        <source>The library lock owner changed. Retry the operation and review the new owner before recovering it.</source>
        <translation>El propietario del bloqueo de la biblioteca ha cambiado. Reintenta la operación y revisa el nuevo propietario antes de recuperar el acceso.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="493"/>
        <source>Unable to remove the maintenance lock: %1. Make sure the file is not read-only and that you can write to the library data folder, then retry.</source>
        <translation>No se pudo eliminar el bloqueo de mantenimiento: %1. Asegúrate de que el archivo no sea de solo lectura y de que puedas escribir en la carpeta de datos de la biblioteca, y vuelve a intentarlo.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="567"/>
        <source>A folder is occupying the maintenance lock file path: %1. Rename or move that folder before retrying.</source>
        <translation>Una carpeta ocupa la ruta del archivo de bloqueo de mantenimiento: %1. Renómbrala o muévela antes de reintentar.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="569"/>
        <source>Unable to create the library lock file: %1. Check write permissions for the library data folder.</source>
        <translation>No se pudo crear el archivo de bloqueo de la biblioteca: %1. Comprueba los permisos de escritura de la carpeta de datos de la biblioteca.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="571"/>
        <source>The library data folder is missing: %1. Restore the folder or recreate the library before updating it.</source>
        <translation>Falta la carpeta de datos de la biblioteca: %1. Restaura la carpeta o vuelve a crear la biblioteca antes de actualizarla.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="577"/>
        <source>The library has a maintenance lock whose owner could not be verified (%1)%2</source>
        <translation>La biblioteca tiene un bloqueo de mantenimiento cuyo propietario no se pudo verificar (%1)%2</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="578"/>
        <source>Another maintenance operation is using this library (%1)%2</source>
        <translation>Otra operación de mantenimiento está usando esta biblioteca (%1)%2</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/data_base_management.cpp" line="574"/>
        <source>Unable to create the library lock file: %1. Check available disk space and access to the library data folder.</source>
        <translation>No se pudo crear el archivo de bloqueo de la biblioteca: %1. Comprueba el espacio disponible y el acceso a la carpeta de datos de la biblioteca.</translation>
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
YACReaderLibraryServer es la versión sin interfaz gráfica (headless) de YACReaderLibrary.

Esta aplicación admite ajustes persistentes; para configurarlos, edita este archivo: %1
Para conocer los ajustes disponibles, consulta la documentación en https://raw.githubusercontent.com/YACReader/yacreader/develop/YACReaderLibraryServer/SETTINGS_README.md</translation>
    </message>
</context>
<context>
    <name>SearchFieldRegistry</name>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="16"/>
        <source>Text, quoted text</source>
        <translation>Texto, texto entre comillas</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="18"/>
        <source>Integer</source>
        <translation>Entero</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="21"/>
        <source>Boolean (true / false)</source>
        <translation>Booleano (true / false)</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="24"/>
        <source>Integer (number of days)</source>
        <translation>Entero (número de días)</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="27"/>
        <source>Enum (comic, manga, westernmanga, webcomic/web, 4koma/yonkoma)</source>
        <translation>Enumeración (comic, manga, westernmanga, webcomic/web, 4koma/yonkoma)</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="100"/>
        <source>Comic title</source>
        <translation>Título del cómic</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="101"/>
        <source>Series name</source>
        <translation>Nombre de la serie</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="102"/>
        <source>Issue number</source>
        <translation>Número del ejemplar</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="103"/>
        <source>Volume identifier</source>
        <translation>Identificador del volumen</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="104"/>
        <source>Reading format</source>
        <translation>Formato de lectura</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="105"/>
        <source>Comic rating</source>
        <translation>Valoración del cómic</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="106"/>
        <source>Textual tags</source>
        <translation>Etiquetas de texto</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="108"/>
        <source>Writer credit</source>
        <translation>Crédito de guion</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="109"/>
        <source>Penciller credit</source>
        <translation>Crédito de dibujo</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="110"/>
        <source>Inker credit</source>
        <translation>Crédito de entintado</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="111"/>
        <source>Colorist credit</source>
        <translation>Crédito de color</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="112"/>
        <source>Letterer credit</source>
        <translation>Crédito de rotulación</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="113"/>
        <source>Cover artist credit</source>
        <translation>Crédito de portada</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="114"/>
        <source>Editor credit</source>
        <translation>Crédito de edición</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="116"/>
        <source>Story arc name</source>
        <translation>Nombre del arco argumental</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="117"/>
        <source>Position within a story arc</source>
        <translation>Posición dentro de un arco argumental</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="118"/>
        <source>Number of issues in a story arc</source>
        <translation>Número de ejemplares del arco argumental</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="119"/>
        <source>Characters appearing in the comic</source>
        <translation>Personajes que aparecen en el cómic</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="120"/>
        <source>Teams appearing in the comic</source>
        <translation>Equipos que aparecen en el cómic</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="121"/>
        <source>Locations appearing in the comic</source>
        <translation>Lugares que aparecen en el cómic</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="122"/>
        <source>Primary character or team</source>
        <translation>Personaje o equipo principal</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="123"/>
        <source>Comic synopsis</source>
        <translation>Sinopsis del cómic</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="125"/>
        <source>Publisher name</source>
        <translation>Nombre de la editorial</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="126"/>
        <source>Publishing imprint</source>
        <translation>Sello editorial</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="127"/>
        <source>Publication format</source>
        <translation>Formato de publicación</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="128"/>
        <source>Recommended age rating</source>
        <translation>Clasificación de edad recomendada</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="129"/>
        <source>Comic genre</source>
        <translation>Género del cómic</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="130"/>
        <source>ISO language code</source>
        <translation>Código de idioma ISO</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="131"/>
        <source>Publication date metadata</source>
        <translation>Metadatos de la fecha de publicación</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="132"/>
        <source>Series grouping metadata</source>
        <translation>Metadatos de agrupación de series</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="133"/>
        <source>Alternate series name</source>
        <translation>Nombre alternativo de la serie</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="134"/>
        <source>Alternate issue number</source>
        <translation>Número alternativo del ejemplar</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="135"/>
        <source>Alternate series issue count</source>
        <translation>Cantidad de ejemplares de la serie alternativa</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="136"/>
        <source>Number of issues in the series</source>
        <translation>Número de ejemplares de la serie</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="138"/>
        <source>Whether the comic is marked as read</source>
        <translation>Si el cómic está marcado como leído</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="139"/>
        <source>Whether reading has started</source>
        <translation>Si la lectura ha comenzado</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="140"/>
        <source>Whether metadata has been edited</source>
        <translation>Si se han editado los metadatos</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="141"/>
        <source>Whether the comic is in color</source>
        <translation>Si el cómic es a color</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="142"/>
        <source>Number of pages</source>
        <translation>Número de páginas</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="143"/>
        <source>Comic file name</source>
        <translation>Nombre del archivo del cómic</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="144"/>
        <source>When the item was added</source>
        <translation>Cuándo se añadió el elemento</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="145"/>
        <source>When the comic was last opened</source>
        <translation>Cuándo se abrió el cómic por última vez</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="146"/>
        <source>Comic notes</source>
        <translation>Notas del cómic</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="147"/>
        <source>Review text</source>
        <translation>Texto de la reseña</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="149"/>
        <source>Parent folder name</source>
        <translation>Nombre de la carpeta superior</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="150"/>
        <source>Default reading format for the folder</source>
        <translation>Formato de lectura predeterminado de la carpeta</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="151"/>
        <source>Whether the folder is complete</source>
        <translation>Si la carpeta está completa</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="152"/>
        <source>Whether the folder is marked as finished</source>
        <translation>Si la carpeta está marcada como finalizada</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/search_field_registry.cpp" line="153"/>
        <source>When the folder was updated</source>
        <translation>Cuándo se actualizó la carpeta</translation>
    </message>
</context>
<context>
    <name>YACReader</name>
    <message>
        <location filename="../YACReaderLibrary/yacreader_local_server.cpp" line="678"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="328"/>
        <source>A comic can only be deleted permanently from the Trash.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="185"/>
        <source>The destination folder could not be created.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="188"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="346"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="582"/>
        <source>The comic file could not be moved. Close any program using it and try again.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="271"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="274"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="280"/>
        <source>The comic could not be removed from the trash.</source>
        <translation type="unfinished"></translation>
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
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="313"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="397"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="482"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="553"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="673"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="714"/>
        <source>The library database could not be opened.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="318"/>
        <source>The comic is not part of this library any more.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="322"/>
        <source>The comic is not inside the library.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="332"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="492"/>
        <source>The comic file could not be moved to the recycle bin. Close any program using it and try again.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="336"/>
        <source>The comic could not be removed from the library.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="340"/>
        <source>The file was deleted, but the library could not forget the comic.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="350"/>
        <source>deleted</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="362"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="368"/>
        <source>The comic could not be moved to the trash. The file was put back.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="436"/>
        <source>The comic is already in the trash. Delete it permanently with Shift+Delete.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="497"/>
        <source>The file was moved to the recycle bin, but the library could not forget the comic.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="561"/>
        <source>The metadata of this comic is not in the library any more.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="578"/>
        <source>The file of this comic is not in the trash any more.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="583"/>
        <source>restored</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="587"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="613"/>
        <source>The comic could not be restored. The file was left in the trash.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="681"/>
        <source>The trash could not be read.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="728"/>
        <source>The comics of this folder could not be read.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="745"/>
        <source>Some comics of this folder could not be deleted.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="401"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="405"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="486"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="490"/>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="557"/>
        <source>The comic is not in the trash any more.</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="413"/>
        <source>deleting</source>
        <translation type="unfinished"></translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/db/comic_deletion.cpp" line="415"/>
        <source>The comic file could not be deleted. Close any program using it and try again.</source>
        <translation type="unfinished"></translation>
    </message>
</context>
<context>
    <name>YACReader::XMLInfoLibraryScanner</name>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="64"/>
        <source>The library database is missing. Restore a backup or recreate the library before rescanning XML information.</source>
        <translation>Falta la base de datos de la biblioteca. Restaura una copia de seguridad o vuelve a crear la biblioteca antes de reescanear la información XML.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="76"/>
        <source>Unable to load the archive backend: %1</source>
        <translation>No se pudo cargar el motor de archivos comprimidos: %1</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="91"/>
        <source>Unable to start an XML rescan transaction.</source>
        <translation>No se pudo iniciar una transacción de reescaneo XML.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="107"/>
        <source>The selected folder is no longer in this library. Reload the library before rescanning.</source>
        <translation>La carpeta seleccionada ya no está en esta biblioteca. Vuelve a cargar la biblioteca antes de reescanear.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="109"/>
        <source>Unable to read comics for the XML rescan.</source>
        <translation>No se pudieron leer los cómics para el reescaneo XML.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="113"/>
        <source>Unable to commit XML metadata changes.</source>
        <translation>No se pudieron confirmar los cambios en los metadatos XML.</translation>
    </message>
    <message>
        <location filename="../YACReaderLibrary/xml_info_library_scanner.cpp" line="157"/>
        <source>Unable to update XML metadata for %1.</source>
        <translation>No se pudieron actualizar los metadatos XML de %1.</translation>
    </message>
</context>
<context>
    <name>YACReaderLibrary</name>
    <message>
        <location filename="../YACReaderLibrary/yacreader_local_server.cpp" line="494"/>
        <source>YACReader Library is running without a window, so it cannot show comics.</source>
        <translation type="unfinished"></translation>
    </message>
</context>
</TS>
