"""Convert the PS2 PSS intro movies to the MPEG-1 files played by the port."""
import os
import shutil
import subprocess
import sys

from .pss import extract_audio

INTROS = ('MSLOGO', 'ESLOGO', 'AGE2')
# The first 75 frames (3 s at 25 fps) of the AGE2 intro are black.
AGE2_SKIP_FRAMES = 75


def find_ffmpeg():
    try:
        import imageio_ffmpeg
        path = imageio_ffmpeg.get_ffmpeg_exe()
        if path and os.path.exists(path):
            return path
    except Exception:  # noqa: BLE001 - fall back to a system ffmpeg
        pass
    return shutil.which('ffmpeg')


def _run(cmd):
    kwargs = {}
    if sys.platform == 'win32':
        kwargs['creationflags'] = 0x08000000  # CREATE_NO_WINDOW
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kwargs)
    if result.returncode != 0:
        raise RuntimeError(result.stderr.decode('utf-8', 'replace')[-800:])


def convert_intro(ffmpeg, name, pss_path, work_dir, output):
    with open(pss_path, 'rb') as f:
        audio = extract_audio(f.read())
    ads_path = os.path.join(work_dir, name + '.ads')
    with open(ads_path, 'wb') as f:
        f.write(audio)
    video_filter, audio_filter = 'scale=320:240,setsar=1', 'apad'
    if name == 'AGE2':
        video_filter = ('trim=start_frame=%d,setpts=PTS-STARTPTS,scale=320:240,setsar=1'
                        % AGE2_SKIP_FRAMES)
        audio_filter = 'atrim=start=%g,asetpts=PTS-STARTPTS,apad' % (AGE2_SKIP_FRAMES / 25)
    _run([ffmpeg, '-hide_banner', '-loglevel', 'error', '-y', '-i', pss_path, '-i', ads_path,
          '-map', '0:v:0', '-map', '1:a:0', '-vf', video_filter, '-r', '25',
          '-c:v', 'mpeg1video', '-b:v', '1000k', '-maxrate', '1500k', '-bufsize', '327680',
          '-g', '12', '-bf', '0', '-c:a', 'mp2', '-b:a', '128k', '-ar', '44100', '-ac', '2',
          '-af', audio_filter, '-shortest', '-f', 'mpeg', output])
