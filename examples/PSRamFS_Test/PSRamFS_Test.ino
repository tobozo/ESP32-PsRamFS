// PSRamFS Example sketch
#include <PSRamFS.h> // https://github.com/tobozo/ESP32-PsRamFS

// see https://github.com/espressif/arduino-esp32/commit/f6c9faf4daeff4ac6bcfafd55dbb1fb922b304ed
const char* fs_file_path( fs::File *file ) {
  #if defined ESP_IDF_VERSION_MAJOR && ESP_IDF_VERSION_MAJOR >= 4
    return file->path();
  #else
    return file->name();
  #endif
}

#define UNIT_TESTS

#ifdef UNIT_TESTS
  #include "tests/vfs_pfs_tests.h"
#endif



#define PFS_TEST_ASSERT(cond, msg)                                                 \
  do {                                                                         \
    if (!(cond)) {                                                             \
      Serial.printf("[FAIL] %s (line %d)\n", msg, __LINE__);                   \
      while (1)                                                                \
        delay(100);                                                            \
    } else {                                                                   \
      Serial.printf("[PASS] %s\n", msg);                                       \
    }                                                                          \
  } while (0)


void listDirRecursive(fs::FS &fs, const char *dirname, uint8_t levels,
                      int &fileCount, int &dirCount, bool test=false) {
  File root = fs.open(dirname);
  if( test )
    PFS_TEST_ASSERT(root && root.isDirectory(), "Opened directory for traversal");

  File entry = root.openNextFile();
  while (entry) {
    if (entry.isDirectory()) {
      dirCount++;
      Serial.printf("  [DIR ] %s\n", entry.path());
      if (levels > 0) {
        // Tests per-handle iterator isolation (opening nested dir inside loop)
        listDirRecursive(fs, entry.path(), levels - 1, fileCount, dirCount, test);
      }
    } else {
      fileCount++;
      Serial.printf("  [FILE] %s (%u bytes)\n", entry.path(), entry.size());
    }
    entry = root.openNextFile();
  }
}

void runDirectoryTests() {
  Serial.println("\n=== Starting ESP32-PsRamFS Directory Tests ===");

  // 1. Mount filesystem
  PFS_TEST_ASSERT(PSRamFS.begin(true), "Mount PSRamFS");

  // 2. Create directories & test path normalization (trailing/double slashes)
  PFS_TEST_ASSERT(PSRamFS.mkdir("/alpha"), "mkdir /alpha");
  PFS_TEST_ASSERT(PSRamFS.mkdir("/alpha/beta"), "mkdir /alpha/beta");
  PFS_TEST_ASSERT(PSRamFS.exists("/alpha"), "exists(/alpha) is true");
  PFS_TEST_ASSERT(PSRamFS.exists("/alpha/"), "exists(/alpha/) with trailing slash");
  PFS_TEST_ASSERT(PSRamFS.exists("//alpha//beta"), "exists(//alpha//beta) normalized");

  // 3. Verify isDirectory() vs regular files
  File d = PSRamFS.open("/alpha");
  PFS_TEST_ASSERT(d && d.isDirectory(), "open('/alpha').isDirectory() == true");
  d.close();

  File f1 = PSRamFS.open("/alpha/one.txt", "w");
  PFS_TEST_ASSERT(f1 && !f1.isDirectory(), "Create /alpha/one.txt");
  f1.print("hello");
  f1.close();

  File f2 = PSRamFS.open("/alpha/beta/two.txt", "w");
  PFS_TEST_ASSERT(f2 && !f2.isDirectory(), "Create /alpha/beta/two.txt");
  f2.print("world");
  f2.close();

  // 4. Test recursive openNextFile() & readdir_r()
  int files = 0, dirs = 0;
  listDirRecursive(PSRamFS, "/", 3, files, dirs, true);
  PFS_TEST_ASSERT(dirs == 2, "Recursive scan found 2 directories (/alpha, /alpha/beta)");
  PFS_TEST_ASSERT(files == 2, "Recursive scan found 2 files (one.txt, two.txt)");

  // 5. Test directory rename & child path rewriting
  PFS_TEST_ASSERT(PSRamFS.rename("/alpha", "/renamed"), "Rename /alpha -> /renamed");
  PFS_TEST_ASSERT(!PSRamFS.exists("/alpha"), "Old path /alpha no longer exists");
  PFS_TEST_ASSERT(PSRamFS.exists("/renamed/one.txt"), "Child file /renamed/one.txt updated");
  PFS_TEST_ASSERT(PSRamFS.exists("/renamed/beta/two.txt"), "Nested file /renamed/beta/two.txt updated");

  // 6. Test rmdir() enforcement (must fail when non-empty, succeed when empty)
  PFS_TEST_ASSERT(!PSRamFS.rmdir("/renamed/beta"), "rmdir fails on non-empty directory");
  PFS_TEST_ASSERT(PSRamFS.remove("/renamed/beta/two.txt"), "Remove /renamed/beta/two.txt");
  PFS_TEST_ASSERT(PSRamFS.rmdir("/renamed/beta"), "rmdir succeeds after emptying /renamed/beta");

  // Clean up remaining items
  PFS_TEST_ASSERT(PSRamFS.remove("/renamed/one.txt"), "Remove /renamed/one.txt");
  PFS_TEST_ASSERT(PSRamFS.rmdir("/renamed"), "rmdir /renamed");

  Serial.println("=== All Directory Tests Passed! ===");
}




size_t getFileSize(fs::FS &fs, const char * path)
{
  File file = fs.open(path);
  if(!file || file.isDirectory()){
    ESP_LOGE(TAG, "Failed to open file for reading : %s", path);
    return 0;
  }
  size_t fileSize = file.size();
  file.close();
  return fileSize;
}



bool readFile(fs::FS &fs, const char * path)
{
  delay(100);
  ESP_LOGW(TAG, "Will open file for reading: %s", path);

  File file = fs.open(path);
  if(!file || file.isDirectory()){
    ESP_LOGE(TAG, "Failed to open file for reading : %s", path);
    return false;
  }

  if( !file.available() ) {
    ESP_LOGE(TAG, "CANNOT read from file: %s", path);
  } else {
    ESP_LOGD(TAG, "Will read from file: %s", path);

    delay(100);
    Serial.println();

    int32_t lastPosition = -1;
    while( file.available() ) {
      size_t position = file.position();
      char a = file.read();
      Serial.write( a );
      if( lastPosition == position ) { // uh-oh
        return false;
        break;
      } else {
        lastPosition = position;
      }
    }
  }
  Serial.println("\n");
  file.close();
  ESP_LOGW(TAG, "Read done: %s", path);
  return true;
}



bool writeFile(fs::FS &fs, const char * path, const char * message)
{
  delay(100);

  ESP_LOGW(TAG, "Will truncate %s using %s mode", path, FILE_WRITE );

  File file = fs.open(path, FILE_WRITE);

  if(!file){
    ESP_LOGE(TAG, "Failed to open file %s for writing", path);
    return false;
  } else {
    ESP_LOGD(TAG, "Truncated file: %s", path);
  }
  if( file.write( (const uint8_t*)message, strlen(message)+1 ) ) {
    ESP_LOGD(TAG, "- data written");
  } else {
    ESP_LOGE(TAG, "- write failed\n");
    return false;
  }
  file.close();
  ESP_LOGW(TAG, "Write done: %s", path);
  return true;
}



bool appendFile(fs::FS &fs, const char * path, const char * message)
{
  delay(100);

  ESP_LOGW(TAG, "Will append %s using %s mode", path, FILE_APPEND );

  File file = fs.open(path, FILE_APPEND);
  if(!file){
    ESP_LOGE(TAG, "- failed to open file for appending");
    return false;
  }
  if( file.write( (const uint8_t*)message, strlen(message)+1 ) ){
    ESP_LOGD(TAG, "- message appended");
  } else {
    ESP_LOGE(TAG, "- append failed\n");
    return false;
  }
  file.close();
  ESP_LOGW(TAG, "Appending done: %s", path);
  return true;
}



bool renameFile(fs::FS &fs, const char * path1, const char * path2)
{
  delay(100);
  ESP_LOGW(TAG, "Renaming file %s to %s\r\n", path1, path2);
  if (fs.rename(path1, path2)) {
    ESP_LOGD(TAG, "- file renamed");
    return true;
  } else {
    ESP_LOGE(TAG, "- rename failed");
  }
  return false;
}



bool deleteFile(fs::FS &fs, const char * path)
{
  delay(100);
  ESP_LOGW(TAG, "Deleting file: %s\r\n", path);
  if(fs.remove(path)){
    ESP_LOGD(TAG, "- file deleted");
    return true;
  } else {
    ESP_LOGE(TAG, "- delete failed");
  }
  return false;
}



bool testFileIO(fs::FS &fs, const char * path)
{
  delay(100);
  ESP_LOGW(TAG, "Testing file I/O with %s\r\n", path);

  static uint8_t buf[512];
  size_t len = 0;
  File file = fs.open(path, FILE_WRITE);
  if(!file){
    ESP_LOGE(TAG, "- failed to open file for writing");
    return false;
  }

  size_t i;
  ESP_LOGD(TAG, "- writing" );
  uint32_t start = millis();
  for(i=0; i<1024; i++){
    if ((i & 0x001F) == 0x001F){
      //Serial.printf("\n[%d]", i);
      Serial.print(".");
    }
    file.write(buf, 512);
  }
  Serial.println("");
  uint32_t end = millis() - start;
  ESP_LOGW(TAG, " - %u bytes written in %u ms\r\n", 1024 * 512, end);
  //Serial.print(".");
  file.close();


  File file2 = fs.open(path);
  start = millis();
  end = start;
  i = 0;
  if(file2 && !file2.isDirectory()){
    len = file2.size();
    size_t flen = len;
    start = millis();
    ESP_LOGD(TAG, "- reading" );
    while(len){
      size_t toRead = len;
      if(toRead > 512){
        toRead = 512;
      }
      file2.read(buf, toRead);
      if ((i++ & 0x001F) == 0x001F){
        Serial.print(".");
      }
      len -= toRead;
    }
    Serial.println("");
    end = millis() - start;
    ESP_LOGW(TAG, "- %u bytes read in %u ms\r\n", flen, end);
    file2.close();
  } else {
    ESP_LOGE(TAG, "- failed to open file for reading");
    return false;
  }
  return true;
}


size_t lastCursor = 0;

bool seekLog( fs::File &file, const char* strref, size_t offset, int mode = 0 )
{
  size_t index = offset;
  size_t len = strlen(strref);
  if( ! file.seek( index, (fs::SeekMode)mode ) ) {
    ESP_LOGD(TAG, "Seek call failed at (maybe unrealistic) offset %d using mode %d", index, mode );
    return false;
  }
  char a = file.read();

  switch( mode ) {
    case 0: /* seek_set */
      index = offset;
    break;
    case 1: /* seek cur */
      if( lastCursor + offset > len ) {
        index = len;
      } else {
        index = lastCursor + offset;
      }
    break;
    case 2: /* seek end */
      if( offset >= len ) {
        index = 0;
      } else {
        index = len - offset;
        if(offset>0) {
          index++;
        }
      }
    break;
    default:
      // uh-oh
      ESP_LOGE(TAG, "Bad mode value: %d, halting", mode);
      return false;
      while(1);
  }

  if( index == len ) a = 0x00; // EOF

  if( a != strref[index] ) {
    ESP_LOGE(TAG, "Seek test error at offset %d / mode %d / index %d, expected 0x%02x '%s', got 0x%02x '%s'", offset, mode, index, strref[index], String(strref[index]).c_str(), a, String(a).c_str() );
    return false;
  } else {
    ESP_LOGD(TAG, "Seek test success at offset %d / mode %d, current index=%d", offset, mode, index );
  }

  lastCursor = index;

  return true;
}



bool testSeek(fs::FS &fs)
{
  char message[] = "abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789";
  const char* path = "/test-seek.txt";
  size_t len = strlen(message);

  writeFile(PSRamFS, path, message);

  File file = fs.open(path, "r+");
  if(!file || file.isDirectory()){
    ESP_LOGE(TAG, "Failed to open file for reading : %s", path);
    return false;
  }

  // success tests
  seekLog( file, message, 0,  2 );  // seek end
  seekLog( file, message, 12, 2 ); // seek end with -12 offset
  // this test is expected to fail, but still set the cursor
  seekLog( file, message, len*1024, 2 ); // seek end (actually seek start with enormous offset)

  int pos = 0;
  file.seek(0);
  bool overflowed = true;
  while( pos < 1000 ) {
    pos++;
    if( !file.seek( 3, (fs::SeekMode)1) ) {
      // should happen at EOF
      overflowed = false;
      break;
    }
  }
  if( !overflowed ) {
    ESP_LOGD(TAG, "seek(seek_cur) successfully found EOF" );
  } else {
    ESP_LOGE(TAG, "seek(seek_cur) failed to find EOF" );
    return false;
  }

  for(int i=0;i<30;i++) {
    size_t random_index = random( len );
    seekLog( file, message, random_index, 0 );
  }


  for(int i=0;i<len;i++) {
    size_t random_index = rand()%len;
    char random_char = (rand()%(128-32))+31;
    //ESP_LOGE(TAG, "random char : %s", String(random_char).c_str() );
    file.seek( random_index );
    file.write( random_char/*message[random_index]*/ );
    message[random_index] = random_char;
    seekLog( file, message, random_index, 2 );
  }

  file.close();

  return true;
}


void setup()
{
  Serial.begin(115200);
  Serial.setDebugOutput(true);
  Serial.println();
  delay(2000);

  #ifdef UNIT_TESTS
    // - testing the vfs layer from pfs.c
    UNITY_BEGIN();

    Serial.printf("Free PSRAM: %d\n", ESP.getFreePsram() );

    RUN_TEST(test_setup_teardown);
    RUN_TEST(test_can_format_mounted_partition);

    Serial.printf("Free PSRAM: %d\n", ESP.getFreePsram() );

    UNITY_END(); // stop unit testing
  #endif

  if( ! PSRamFS.setPartitionSize( ESP.getFreePsram()/2 ) ) { // try to allocate half of psram
    Serial.println("Failed to allocate half of PSRam, will use heap instead");
  }

  // - testing the fs::FS layer from PSRamFS.cpp
  if(!PSRamFS.begin()){
    ESP_LOGE(TAG, "PSRamFS Mount Failed");
    return;
  }

  ESP_LOGD(TAG, "Total space: %10u", PSRamFS.totalBytes());
  ESP_LOGD(TAG, "Free space: %10u", PSRamFS.freeBytes());


  runDirectoryTests();
  // return;

  int files = 0, dirs = 0;
  listDirRecursive(PSRamFS, "/", 10, files, dirs);

  PFS_TEST_ASSERT(testSeek(PSRamFS), "Seek test");

  PFS_TEST_ASSERT(writeFile(PSRamFS, "/blah.txt", "BLAH !"), "Write to /blah.txt");

  ESP_LOGD(TAG, "FileSize: %d", getFileSize(PSRamFS, "/blah.txt") );


  PFS_TEST_ASSERT(writeFile(PSRamFS, "/oops.ico", "???????????????"), "Write to /oops.ico");

  listDirRecursive(PSRamFS, "/", 10, files, dirs);

  PFS_TEST_ASSERT(writeFile(PSRamFS, "/hello.txt", "Hello "), "Overwrite existing file");
  PFS_TEST_ASSERT(appendFile(PSRamFS, "/hello.txt", "World!"), "Append to existing file");
  PFS_TEST_ASSERT(readFile(PSRamFS, "/hello.txt"), "Read modified file");

  listDirRecursive(PSRamFS, "/", 10, files, dirs);

  PFS_TEST_ASSERT(renameFile(PSRamFS, "/hello.txt", "/foo.txt"), "Rename file");
  PFS_TEST_ASSERT(readFile(PSRamFS, "/foo.txt"), "Read renamed file");
  PFS_TEST_ASSERT(deleteFile(PSRamFS, "/foo.txt"), "Delete renamed file");

  listDirRecursive(PSRamFS, "/", 10, files, dirs);

  PFS_TEST_ASSERT(testFileIO(PSRamFS, "/test.txt"), "Test file i/o");

  if( PSRamFS.mkdir("/") ) { // should fail
    ESP_LOGE(TAG, "Shouldn't root dir creation fail?");
  }
  PFS_TEST_ASSERT(PSRamFS.mkdir("/blah"), "Create /blah dir");
  PFS_TEST_ASSERT(PSRamFS.mkdir("/blah/whoops"), "Create /blah/whoops dir");
  PFS_TEST_ASSERT(PSRamFS.mkdir("/blah/whoops/zilch"), "Create /blah/whoops/zilch dir");
  PFS_TEST_ASSERT(PSRamFS.mkdir("/blah/bummer"), "Create /blah/bummer dir");
  PFS_TEST_ASSERT(PSRamFS.mkdir("/blah/whoops/splat"), "Create /blah/whoops/splat dir");
  PFS_TEST_ASSERT(!PSRamFS.mkdir("/some/very/deep/folder/structure"), "Try to create orphan dir"); // should fail
  PFS_TEST_ASSERT(writeFile(PSRamFS, "/this/folder/does/not/exist/yet/goodbye.txt", "you say hello, I say goodbye"), "File creation with implicit dir creation");
  PFS_TEST_ASSERT(writeFile(PSRamFS, "/this/folder/does/partially/exist/goodbye.txt", "you say hello, I say goodbye"), "File creation with explicit dir creation");
  PFS_TEST_ASSERT(appendFile(PSRamFS, "/this/folder/does/partially/exist/goodbye.txt", " hasta la vista"), "Append to file");

  PFS_TEST_ASSERT(PSRamFS.rmdir("/blah/whoops/splat"), "Remove splat dir");

  PFS_TEST_ASSERT(!PSRamFS.rmdir("/this/folder/does"), "Removal of non-empty dir"); // should fail (directory not empty, contains 1 subdir)
  PFS_TEST_ASSERT(!PSRamFS.rmdir("/this/folder/does/not/exist/yet"), "Removal of non-existing dir (1)"); // should fail (directory not empty, contains 1 file)
  PFS_TEST_ASSERT(deleteFile(PSRamFS, "/this/folder/does/not/exist/yet/goodbye.txt"), "Delete file");
  PFS_TEST_ASSERT(PSRamFS.rmdir("/this/folder/does/not/exist/yet"), "Removal of implicitely created dir"); // should now succeed

  PFS_TEST_ASSERT(!PSRamFS.rmdir("/this/folder/was/never/created"), "Removal of non-existing dir (2)"); // should fail

  PFS_TEST_ASSERT(PSRamFS.rename("/this/folder/does/not", "/this/folder/does/really" ), "Renaming folder");

  ESP_LOGD(TAG, "Free space: %10u\n", PSRamFS.freeBytes());

  listDirRecursive(PSRamFS, "/", 10, files, dirs);

  deleteFile(PSRamFS, "/test.txt");

  listDirRecursive(PSRamFS, "/", 10, files, dirs);

  PSRamFS.end();

  Serial.println("=== All Tests Passed! ===");

}


void loop()
{

}


